#include <hbn/render/render_device.hpp>
#include <hbn/render/ui_renderer.hpp>

#include "gpu_marker.hpp"
#include "render_device_impl.hpp"
#include "ui_filter_shaders.hpp"
#if (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
#include <algorithm>
#include <array>
#include <bgfx/bgfx.h>
#include <bimg/bimg.h>
#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/error.h>
#include <cmath>
#include <core/math.h>
#include <cstring>
#include <gfx/framebuffer_cache.h>
#include <gfx/resource_manager.h>
#include <gfx/texture.h>
#include <render/passes/forward_renderer.h>
#include <shader/shader_key.h>
#endif
#include <string>
#include <unordered_map>
#include <vector>
namespace hbn::render {
namespace {
bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

#if (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
constexpr bgfx::ViewId kUiPresentView = 4095;
constexpr bgfx::ViewId kUiFirstLayerView = 2048;
constexpr std::uint64_t kUiState =
    BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_MSAA |
    BGFX_STATE_BLEND_FUNC_SEPARATE(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA,
                                   BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA);
constexpr std::uint64_t kUiCompositeState =
    BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_MSAA |
    BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA);
constexpr std::uint64_t kUiReplaceState =
    BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_MSAA;
constexpr std::uint32_t kUiStencilTest = BGFX_STENCIL_TEST_EQUAL | BGFX_STENCIL_FUNC_RMASK(0xff) |
                                         BGFX_STENCIL_OP_FAIL_S_KEEP | BGFX_STENCIL_OP_FAIL_Z_KEEP |
                                         BGFX_STENCIL_OP_PASS_Z_KEEP;
constexpr std::uint32_t kUiStencilTestInverse =
    BGFX_STENCIL_TEST_NOTEQUAL | BGFX_STENCIL_FUNC_RMASK(0xff) | BGFX_STENCIL_OP_FAIL_S_KEEP |
    BGFX_STENCIL_OP_FAIL_Z_KEEP | BGFX_STENCIL_OP_PASS_Z_KEEP;
constexpr std::uint32_t kUiStencilSet =
    BGFX_STENCIL_TEST_ALWAYS | BGFX_STENCIL_FUNC_REF(1) | BGFX_STENCIL_FUNC_RMASK(0xff) |
    BGFX_STENCIL_OP_FAIL_S_KEEP | BGFX_STENCIL_OP_FAIL_Z_KEEP | BGFX_STENCIL_OP_PASS_Z_REPLACE;
constexpr std::uint32_t kUiStencilIntersect =
    BGFX_STENCIL_TEST_ALWAYS | BGFX_STENCIL_FUNC_REF(1) | BGFX_STENCIL_FUNC_RMASK(0xff) |
    BGFX_STENCIL_OP_FAIL_S_KEEP | BGFX_STENCIL_OP_FAIL_Z_KEEP | BGFX_STENCIL_OP_PASS_Z_INCRSAT;
constexpr std::uint32_t kUiCompositeSampler = BGFX_SAMPLER_UVW_CLAMP | BGFX_SAMPLER_MIN_POINT |
                                              BGFX_SAMPLER_MAG_POINT | BGFX_SAMPLER_MIP_POINT;
bgfx::VertexLayout makeUiLayout() {
    bgfx::VertexLayout layout;
    layout.begin()
        .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
        .end();
    return layout;
}
const bgfx::VertexLayout kUiLayout = makeUiLayout();

#endif
} // namespace
void UiTransform::apply(float& x, float& y) const noexcept {
    const float sourceX = x;
    const float sourceY = y;
    const float transformedX = matrix[0] * sourceX + matrix[4] * sourceY + matrix[12];
    const float transformedY = matrix[1] * sourceX + matrix[5] * sourceY + matrix[13];
    const float w = matrix[3] * sourceX + matrix[7] * sourceY + matrix[15];
    x = transformedX;
    y = transformedY;
    if (std::abs(w) > 1.0e-6f) {
        x /= w;
        y /= w;
    }
}

struct UiRenderer::Impl {
#if (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    struct LayerTarget {
        hbg::gfx::TextureHandle texture;
        hbg::gfx::FrameBufferHandle framebuffer;
        bool valid() const { return texture.valid() && framebuffer.valid(); }
    };
    hbg::gfx::ResourceManager* resources = nullptr;
    hbg::gfx::ProgramHandle program;
    bgfx::ProgramHandle filterProgram{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle filterA{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle filterB{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle filterC{BGFX_INVALID_HANDLE};
    bgfx::UniformHandle filterMask{BGFX_INVALID_HANDLE};
    std::array<bgfx::UniformHandle, 4> filterRows{};
    std::array<LayerTarget, 3> filterTargets{};
    hbg::gfx::UniformHandle sampler;
    hbg::gfx::TextureHandle whiteTexture;
    hbg::gfx::TextureHandle layerDepth;
    std::unordered_map<UiTextureId, hbg::gfx::TextureHandle> textures;
    std::vector<LayerTarget> layers;
    std::vector<UiLayerId> layerStack;
    UiLayerId currentLayer = 0;
    UiLayerId nextLayer = 1;
    bool stencilEnabled = false;
    bool stencilInverse = false;
    std::uint8_t stencilRef = 1;
    UiTextureId nextTexture = 1;
    bgfx::ViewId currentView = kUiPresentView;
    bgfx::ViewId nextPassView = kUiFirstLayerView;
    hbg::Mat4 projection{};
    GpuMarker* gpuMarker = nullptr;

    Impl() {
        for (bgfx::UniformHandle& uniform : filterRows) {
            uniform = bgfx::UniformHandle{BGFX_INVALID_HANDLE};
        }
    }
#endif
    UiScissor scissor;
    UiFrameStats stats;
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    bool initialized = false;

#if (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    void destroyLayerTargets() {
        if (resources != nullptr) {
            for (LayerTarget& layer : layers) {
                if (layer.framebuffer.valid()) {
                    resources->destroyFrameBuffer(layer.framebuffer);
                }
                if (layer.texture.valid()) {
                    resources->destroyTexture(layer.texture);
                }
                layer = {};
            }
            for (LayerTarget& target : filterTargets) {
                if (target.framebuffer.valid()) {
                    resources->destroyFrameBuffer(target.framebuffer);
                }
                if (target.texture.valid()) {
                    resources->destroyTexture(target.texture);
                }
                target = {};
            }
        }
        layers.clear();
    }
    void destroyFilterTargets() {
        if (resources != nullptr) {
            for (LayerTarget& target : filterTargets) {
                if (target.framebuffer.valid()) {
                    resources->destroyFrameBuffer(target.framebuffer);
                }
                if (target.texture.valid()) {
                    resources->destroyTexture(target.texture);
                }
                target = {};
            }
        }
    }
    void destroySharedDepth() {
        if (resources != nullptr && layerDepth.valid()) {
            resources->destroyTexture(layerDepth);
        }
        layerDepth = {};
    }
    LayerTarget createLayerTarget(const std::size_t index, const bool withDepth) {
        LayerTarget target;
        if (resources == nullptr || width == 0 || height == 0) {
            return target;
        }
        hbg::gfx::TextureDesc desc;
        desc.width = width;
        desc.height = height;
        desc.format = hbg::gfx::TextureFormat::RGBA8;
        desc.flags = BGFX_SAMPLER_UVW_CLAMP;
        desc.renderTarget = true;
        desc.name = "ui.layer." + std::to_string(index);
        target.texture = resources->createTexture(desc);
        if (!target.texture.valid()) {
            return {};
        }
        hbg::gfx::FrameBufferKey key;
        key.attachments.push_back(target.texture);
        key.mips.push_back(0);
        if (withDepth && layerDepth.valid()) {
            key.attachments.push_back(layerDepth);
            key.mips.push_back(0);
        }
        target.framebuffer = resources->createFrameBuffer(key, desc.name + ".fb");
        if (!target.framebuffer.valid()) {
            resources->destroyTexture(target.texture);
            return {};
        }
        return target;
    }
    bool ensureLayer(const UiLayerId layer) {
        while (layers.size() <= layer) {
            const std::size_t index = layers.size();
            layers.push_back(createLayerTarget(index, true));
        }
        return layer < layers.size() && layers[layer].valid();
    }
    bool ensureSharedDepth() {
        if (layerDepth.valid()) {
            return true;
        }
        if (resources == nullptr || width == 0 || height == 0) {
            return false;
        }
        hbg::gfx::TextureDesc desc;
        desc.width = width;
        desc.height = height;
        desc.format = hbg::gfx::TextureFormat::D24S8;
        desc.depthStencil = true;
        desc.name = "ui.layer.depth";
        layerDepth = resources->createTexture(desc);
        return layerDepth.valid();
    }

    bool ensureFilterTarget(const std::size_t index) {
        if (index >= filterTargets.size()) {
            return false;
        }
        if (!filterTargets[index].valid()) {
            filterTargets[index] = createLayerTarget(1000 + index, false);
        }
        return filterTargets[index].valid();
    }
    void destroyFilterProgram() {
        for (bgfx::UniformHandle& uniform : filterRows) {
            if (bgfx::isValid(uniform)) {
                bgfx::destroy(uniform);
            }
            uniform = BGFX_INVALID_HANDLE;
        }
        if (bgfx::isValid(filterA)) {
            bgfx::destroy(filterA);
        }
        if (bgfx::isValid(filterB)) {
            bgfx::destroy(filterB);
        }
        if (bgfx::isValid(filterC)) {
            bgfx::destroy(filterC);
        }
        if (bgfx::isValid(filterMask)) {
            bgfx::destroy(filterMask);
        }
        filterA = BGFX_INVALID_HANDLE;
        filterB = BGFX_INVALID_HANDLE;
        filterC = BGFX_INVALID_HANDLE;
        filterMask = BGFX_INVALID_HANDLE;
        if (bgfx::isValid(filterProgram)) {
            bgfx::destroy(filterProgram);
        }
        filterProgram = BGFX_INVALID_HANDLE;
    }
    bool createFilterProgram() {
        const bgfx::RendererType::Enum rendererType = bgfx::getRendererType();
        const std::uint8_t* vertexData = nullptr;
        const std::uint8_t* fragmentData = nullptr;
        std::size_t vertexSize = 0;
        std::size_t fragmentSize = 0;
        if (rendererType == bgfx::RendererType::Direct3D11) {
            vertexData = shaders::kUiFilterVertexDxbc;
            vertexSize = shaders::kUiFilterVertexDxbcSize;
            fragmentData = shaders::kUiFilterFragmentDxbc;
            fragmentSize = shaders::kUiFilterFragmentDxbcSize;
        } else if (rendererType == bgfx::RendererType::Vulkan) {
            vertexData = shaders::kUiFilterVertexSpirv;
            vertexSize = shaders::kUiFilterVertexSpirvSize;
            fragmentData = shaders::kUiFilterFragmentSpirv;
            fragmentSize = shaders::kUiFilterFragmentSpirvSize;
        } else {
            return false;
        }
        bgfx::ShaderHandle vertex =
            bgfx::createShader(bgfx::copy(vertexData, static_cast<std::uint32_t>(vertexSize)));
        bgfx::ShaderHandle fragment =
            bgfx::createShader(bgfx::copy(fragmentData, static_cast<std::uint32_t>(fragmentSize)));
        if (!bgfx::isValid(vertex) || !bgfx::isValid(fragment)) {
            if (bgfx::isValid(vertex)) {
                bgfx::destroy(vertex);
            }
            if (bgfx::isValid(fragment)) {
                bgfx::destroy(fragment);
            }
            return false;
        }
        filterProgram = bgfx::createProgram(vertex, fragment, true);
        if (!bgfx::isValid(filterProgram)) {
            return false;
        }
        filterA = bgfx::createUniform("u_filterA", bgfx::UniformType::Vec4);
        filterB = bgfx::createUniform("u_filterB", bgfx::UniformType::Vec4);
        filterC = bgfx::createUniform("u_filterC", bgfx::UniformType::Vec4);
        filterMask = bgfx::createUniform("s_mask", bgfx::UniformType::Sampler);
        for (std::size_t index = 0; index < filterRows.size(); ++index) {
            const std::string name = "u_filterRow" + std::to_string(index);
            filterRows[index] = bgfx::createUniform(name.c_str(), bgfx::UniformType::Vec4);
        }
        for (const bgfx::UniformHandle uniform : filterRows) {
            if (!bgfx::isValid(uniform)) {
                destroyFilterProgram();
                return false;
            }
        }
        if (!bgfx::isValid(filterA) || !bgfx::isValid(filterB) || !bgfx::isValid(filterC) ||
            !bgfx::isValid(filterMask)) {
            destroyFilterProgram();
            return false;
        }
        return true;
    }
    bool beginTargetPass(const LayerTarget& target, const bool clearColor,
                         const bool clearStencil = false) {
        if (!target.valid() || nextPassView >= kUiPresentView) {
            return false;
        }
        const auto* frameBuffer = resources->frameBuffer(target.framebuffer);
        if (frameBuffer == nullptr || !frameBuffer->valid()) {
            return false;
        }
        const bgfx::ViewId view = nextPassView++;
        bgfx::setViewName(view, "RmlUiLayer");
        bgfx::setViewMode(view, bgfx::ViewMode::Sequential);
        bgfx::setViewFrameBuffer(view, frameBuffer->native());
        std::uint16_t clearFlags = BGFX_CLEAR_NONE;
        if (clearColor) {
            clearFlags |= BGFX_CLEAR_COLOR;
        }
        if (clearStencil) {
            clearFlags |= BGFX_CLEAR_STENCIL;
        }
        bgfx::setViewClear(view, clearFlags, 0x00000000, 1.0f, 0);
        bgfx::setViewRect(view, 0, 0, width, height);
        bgfx::setViewTransform(view, nullptr, projection.data());
        bgfx::setScissor(0, 0, width, height);
        bgfx::touch(view);
        currentView = view;
        return true;
    }
    bool beginPass(const UiLayerId layer, const bool clearColor, const bool clearStencil = false) {
        if (!ensureLayer(layer)) {
            return false;
        }
        if (!beginTargetPass(layers[layer], clearColor, clearStencil)) {
            return false;
        }
        currentLayer = layer;
        return true;
    }
    void applyStencil() const {
        if (!stencilEnabled) {
            bgfx::setStencil(BGFX_STENCIL_NONE, BGFX_STENCIL_NONE);
            return;
        }
        const std::uint32_t stencil = (stencilInverse ? kUiStencilTestInverse : kUiStencilTest) |
                                      BGFX_STENCIL_FUNC_REF(stencilRef);
        bgfx::setStencil(stencil, stencil);
    }
    void applyScissor(const std::int32_t x, const std::int32_t y, const std::int32_t widthValue,
                      const std::int32_t heightValue) const {
        bgfx::setScissor(static_cast<std::uint16_t>(x), static_cast<std::uint16_t>(y),
                         static_cast<std::uint16_t>(widthValue),
                         static_cast<std::uint16_t>(heightValue));
    }
    bool submitTextureQuad(const hbg::gfx::TextureHandle sourceTexture, const bool replace,
                           const float alpha, const float brightness, const bool fullScissor) {
        const auto programHandle = resources->program(program);
        const auto samplerHandle = resources->uniform(sampler);
        if (programHandle == nullptr || !programHandle->valid() || samplerHandle == nullptr ||
            !samplerHandle->valid()) {
            return false;
        }
        if (nextPassView > kUiPresentView && currentView != kUiPresentView) {
            return false;
        }
        const std::uint32_t vertexCount = 4;
        const std::uint32_t indexCount = 6;
        if (bgfx::getAvailTransientVertexBuffer(vertexCount, kUiLayout) < vertexCount ||
            bgfx::getAvailTransientIndexBuffer(indexCount, true) < indexCount) {
            return false;
        }
        bgfx::TransientVertexBuffer vertexBuffer{};
        bgfx::TransientIndexBuffer indexBuffer{};
        bgfx::allocTransientVertexBuffer(&vertexBuffer, vertexCount, kUiLayout);
        bgfx::allocTransientIndexBuffer(&indexBuffer, indexCount, true);
        if (vertexBuffer.data == nullptr || indexBuffer.data == nullptr) {
            return false;
        }
        const float a = std::clamp(alpha, 0.0f, 1.0f);
        const float b = std::max(brightness, 0.0f);
        const std::uint32_t color =
            static_cast<std::uint32_t>(std::min(255.0f, b * a * 255.0f)) |
            (static_cast<std::uint32_t>(std::min(255.0f, b * a * 255.0f)) << 8u) |
            (static_cast<std::uint32_t>(std::min(255.0f, b * a * 255.0f)) << 16u) |
            (static_cast<std::uint32_t>(a * 255.0f) << 24u);
        auto* vertices = reinterpret_cast<UiVertex*>(vertexBuffer.data);
        const float w = static_cast<float>(width);
        const float h = static_cast<float>(height);
        vertices[0] = UiVertex{0.0f, 0.0f, 0.0f, 0.0f, color};
        vertices[1] = UiVertex{w, 0.0f, 1.0f, 0.0f, color};
        vertices[2] = UiVertex{w, h, 1.0f, 1.0f, color};
        vertices[3] = UiVertex{0.0f, h, 0.0f, 1.0f, color};
        auto* indices = reinterpret_cast<std::uint32_t*>(indexBuffer.data);
        indices[0] = 0;
        indices[1] = 1;
        indices[2] = 2;
        indices[3] = 0;
        indices[4] = 2;
        indices[5] = 3;
        if (fullScissor) {
            bgfx::setScissor(0, 0, width, height);
        } else {
            std::int32_t x = 0;
            std::int32_t y = 0;
            std::int32_t right = width;
            std::int32_t bottom = height;
            if (scissor.enabled) {
                x = std::clamp(scissor.x, 0, static_cast<std::int32_t>(width));
                y = std::clamp(scissor.y, 0, static_cast<std::int32_t>(height));
                right = std::clamp(scissor.x + scissor.width, x, static_cast<std::int32_t>(width));
                bottom =
                    std::clamp(scissor.y + scissor.height, y, static_cast<std::int32_t>(height));
            }
            if (right <= x || bottom <= y) {
                return false;
            }
            applyScissor(x, y, right - x, bottom - y);
        }
        bgfx::setState(replace ? kUiReplaceState : kUiCompositeState);
        bgfx::setTexture(0, samplerHandle->native(), resources->native(sourceTexture),
                         kUiCompositeSampler);
        bgfx::setVertexBuffer(0, &vertexBuffer);
        bgfx::setIndexBuffer(&indexBuffer, 0, indexCount);
        applyStencil();
        bgfx::submit(currentView, programHandle->native());
        ++stats.compositeDraws;
        return true;
    }
    bool submitLayerQuad(const UiLayerId source, const bool replace, const float alpha,
                         const float brightness, const bool fullScissor) {
        if (!ensureLayer(source)) {
            return false;
        }
        return submitTextureQuad(layers[source].texture, replace, alpha, brightness, fullScissor);
    }
    bool submitFilterPass(const hbg::gfx::TextureHandle sourceTexture, LayerTarget& destination,
                          const float mode, const float sigma, const float offsetX,
                          const float offsetY, const std::array<float, 4>& color,
                          const std::array<float, 16>& matrix,
                          const hbg::gfx::TextureHandle maskTexture = {}) {
        if (!bgfx::isValid(filterProgram)) {
            return false;
        }
        if (!beginTargetPass(destination, true)) {
            return false;
        }
        const auto samplerHandle = resources->uniform(sampler);
        if (samplerHandle == nullptr || !samplerHandle->valid()) {
            return false;
        }
        const std::uint32_t vertexCount = 4;
        const std::uint32_t indexCount = 6;
        bgfx::TransientVertexBuffer vertexBuffer{};
        bgfx::TransientIndexBuffer indexBuffer{};
        bgfx::allocTransientVertexBuffer(&vertexBuffer, vertexCount, kUiLayout);
        bgfx::allocTransientIndexBuffer(&indexBuffer, indexCount, true);
        if (vertexBuffer.data == nullptr || indexBuffer.data == nullptr) {
            return false;
        }
        auto* vertices = reinterpret_cast<UiVertex*>(vertexBuffer.data);
        const float w = static_cast<float>(width);
        const float h = static_cast<float>(height);
        for (int i = 0; i < 4; ++i) {
            vertices[i] =
                UiVertex{i == 1 || i == 2 ? w : 0.0f, i >= 2 ? h : 0.0f,
                         (i == 1 || i == 2) ? 1.0f : 0.0f, i >= 2 ? 1.0f : 0.0f, 0xffffffffu};
        }
        auto* indices = reinterpret_cast<std::uint32_t*>(indexBuffer.data);
        indices[0] = 0;
        indices[1] = 1;
        indices[2] = 2;
        indices[3] = 0;
        indices[4] = 2;
        indices[5] = 3;
        const float paramsA[4] = {mode, 0.0f, sigma, 0.0f};
        const float paramsB[4] = {offsetX, offsetY, 1.0f / w, 1.0f / h};
        bgfx::setUniform(filterA, paramsA);
        bgfx::setUniform(filterB, paramsB);
        bgfx::setUniform(filterC, color.data());
        for (std::size_t row = 0; row < filterRows.size(); ++row) {
            bgfx::setUniform(filterRows[row], matrix.data() + row * 4);
        }
        bgfx::setScissor(0, 0, width, height);
        bgfx::setState(kUiReplaceState);
        bgfx::setStencil(BGFX_STENCIL_NONE, BGFX_STENCIL_NONE);
        bgfx::setTexture(0, samplerHandle->native(), resources->native(sourceTexture),
                         BGFX_SAMPLER_UVW_CLAMP);
        bgfx::setTexture(1, filterMask,
                         resources->native(maskTexture.valid() ? maskTexture : whiteTexture),
                         BGFX_SAMPLER_UVW_CLAMP);
        bgfx::setVertexBuffer(0, &vertexBuffer);
        bgfx::setIndexBuffer(&indexBuffer, 0, indexCount);
        bgfx::submit(currentView, filterProgram);
        ++stats.filterPasses;
        return true;
    }
    void releaseResources() {
        if (resources != nullptr) {
            destroyLayerTargets();
            destroySharedDepth();
            for (const auto& entry : textures) {
                if (entry.second.valid()) {
                    resources->destroyTexture(entry.second);
                }
            }
            textures.clear();
            if (whiteTexture.valid()) {
                resources->destroyTexture(whiteTexture);
            }
            whiteTexture = {};
            if (sampler.valid()) {
                resources->destroyUniform(sampler);
            }
        }
        destroyFilterProgram();
        program = {};
        sampler = {};
        whiteTexture = {};
        textures.clear();
        layers.clear();
        layerStack.clear();
        currentLayer = 0;
        currentView = kUiPresentView;
        nextPassView = kUiFirstLayerView;
        projection = {};
        resources = nullptr;
        nextTexture = 1;
        gpuMarker = nullptr;
    }

#else
    void releaseResources() {}

#endif
    ~Impl() { releaseResources(); }
}; // namespace hbn::render
UiRenderer::UiRenderer() : impl_(std::make_unique<Impl>()) {}
UiRenderer::~UiRenderer() { shutdown(); }
bool UiRenderer::initialize(RenderDevice& device, std::string* error) {

#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)device;
    return fail(error, "UI renderer requires hbg");

#else
    shutdown();
    auto* deviceImpl = device.impl_.get();
    if (deviceImpl == nullptr || !deviceImpl->initialized) {
        return fail(error, "UI renderer requires an initialized RenderDevice");
    }
    impl_->resources = &deviceImpl->device.resources();
    impl_->gpuMarker = &deviceImpl->gpuMarker;
    impl_->program = deviceImpl->renderer.shaderLibrary().program(hbg::shader::PassId::Ui, 0);
    if (!impl_->program.valid()) {
        impl_->releaseResources();
        return fail(error, "UI shader program is unavailable");
    }
    impl_->sampler = impl_->resources->createUniform(
        hbg::gfx::UniformDesc{"s_tex", hbg::gfx::UniformType::Sampler, 1});
    if (!impl_->sampler.valid()) {
        impl_->releaseResources();
        return fail(error, "UI sampler creation failed");
    }
    const std::uint8_t whitePixel[4] = {255, 255, 255, 255};
    hbg::gfx::TextureDesc whiteDesc;
    whiteDesc.width = 1;
    whiteDesc.height = 1;
    whiteDesc.format = hbg::gfx::TextureFormat::RGBA8;
    whiteDesc.flags = BGFX_SAMPLER_UVW_CLAMP;
    whiteDesc.data = whitePixel;
    whiteDesc.dataSize = sizeof(whitePixel);
    whiteDesc.name = "ui.white";
    impl_->whiteTexture = impl_->resources->createTexture(whiteDesc);
    if (!impl_->whiteTexture.valid()) {
        impl_->releaseResources();
        return fail(error, "UI white texture creation failed");
    }
    impl_->createFilterProgram();
    impl_->initialized = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}
void UiRenderer::shutdown() {
    if (impl_ != nullptr) {
        impl_->releaseResources();
    }
}
bool UiRenderer::initialized() const noexcept { return impl_->initialized; }
void UiRenderer::beginFrame(std::uint16_t width, std::uint16_t height) {
    impl_->stats = {};
    impl_->scissor = {};

#if (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    if (!impl_->initialized || width == 0 || height == 0) {
        return;
    }
    if (width != impl_->width || height != impl_->height) {
        impl_->destroyLayerTargets();
        impl_->destroySharedDepth();
    }
    impl_->width = width;
    impl_->height = height;
    impl_->layerStack.clear();
    impl_->nextLayer = 1;
    impl_->currentLayer = 0;
    impl_->stencilEnabled = false;
    impl_->stencilInverse = false;
    impl_->stencilRef = 1;
    impl_->currentView = kUiPresentView;
    impl_->nextPassView = kUiFirstLayerView;
    const bool homogeneous = bgfx::getCaps() != nullptr && bgfx::getCaps()->homogeneousDepth;
    impl_->projection =
        hbg::orthographicRH(0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 0.0f,
                            1000.0f, homogeneous);
    impl_->ensureSharedDepth();
    impl_->beginPass(0, true, true);
    if (impl_->gpuMarker != nullptr && impl_->gpuMarker->mark("UI")) {
        bgfx::setMarker("UI");
    }

#else
    impl_->width = width;
    impl_->height = height;

#endif
}
void UiRenderer::setScissor(const UiScissor& scissor) { impl_->scissor = scissor; }
void UiRenderer::draw(std::span<const UiVertex> vertices, std::span<const std::uint32_t> indices,
                      UiTextureId texture, float translationX, float translationY,
                      const UiTransform* transform) {

#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)vertices;
    (void)indices;
    (void)texture;
    (void)translationX;
    (void)translationY;
    (void)transform;

#else
    if (!impl_->initialized || vertices.empty() || indices.empty() || impl_->resources == nullptr ||
        impl_->width == 0 || impl_->height == 0 || impl_->layers.empty() ||
        impl_->currentView == kUiPresentView) {
        return;
    }
    if (vertices.size() > UINT32_MAX || indices.size() > UINT32_MAX) {
        return;
    }
    const auto program = impl_->resources->program(impl_->program);
    const auto sampler = impl_->resources->uniform(impl_->sampler);
    if (program == nullptr || !program->valid() || sampler == nullptr || !sampler->valid()) {
        return;
    }
    hbg::gfx::TextureHandle textureHandle = impl_->whiteTexture;
    if (texture != 0) {
        const auto found = impl_->textures.find(texture);
        if (found == impl_->textures.end()) {
            return;
        }
        textureHandle = found->second;
    }
    if (!textureHandle.valid()) {
        return;
    }
    const auto vertexCount = static_cast<std::uint32_t>(vertices.size());
    const auto indexCount = static_cast<std::uint32_t>(indices.size());
    if (bgfx::getAvailTransientVertexBuffer(vertexCount, kUiLayout) < vertexCount ||
        bgfx::getAvailTransientIndexBuffer(indexCount, true) < indexCount) {
        return;
    }
    bgfx::TransientVertexBuffer vertexBuffer{};
    bgfx::TransientIndexBuffer indexBuffer{};
    bgfx::allocTransientVertexBuffer(&vertexBuffer, vertexCount, kUiLayout);
    bgfx::allocTransientIndexBuffer(&indexBuffer, indexCount, true);
    if (vertexBuffer.data == nullptr || indexBuffer.data == nullptr) {
        return;
    }
    auto* destination = reinterpret_cast<UiVertex*>(vertexBuffer.data);
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        destination[i] = vertices[i];
        if (transform != nullptr) {
            transform->apply(destination[i].x, destination[i].y);
            destination[i].x += translationX;
            destination[i].y += translationY;
        } else {
            destination[i].x += translationX;
            destination[i].y += translationY;
        }
    }
    std::memcpy(indexBuffer.data, indices.data(), indices.size() * sizeof(std::uint32_t));
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t right = impl_->width;
    std::int32_t bottom = impl_->height;
    if (impl_->scissor.enabled) {
        x = std::clamp(impl_->scissor.x, 0, static_cast<std::int32_t>(impl_->width));
        y = std::clamp(impl_->scissor.y, 0, static_cast<std::int32_t>(impl_->height));
        right = std::clamp(impl_->scissor.x + impl_->scissor.width, x,
                           static_cast<std::int32_t>(impl_->width));
        bottom = std::clamp(impl_->scissor.y + impl_->scissor.height, y,
                            static_cast<std::int32_t>(impl_->height));
    }
    if (impl_->currentLayer == 0) {
        if (right <= x || bottom <= y) {
            return;
        }
        impl_->applyScissor(x, y, right - x, bottom - y);
    } else {
        bgfx::setScissor(0, 0, impl_->width, impl_->height);
    }
    bgfx::setState(kUiState);
    bgfx::setTexture(0, sampler->native(), impl_->resources->native(textureHandle),
                     BGFX_SAMPLER_UVW_CLAMP);
    bgfx::setVertexBuffer(0, &vertexBuffer);
    bgfx::setIndexBuffer(&indexBuffer, 0, indexCount);
    impl_->applyStencil();
    bgfx::submit(impl_->currentView, program->native());
    ++impl_->stats.drawCalls;
    impl_->stats.vertices += vertexCount;
    impl_->stats.textures = static_cast<std::uint32_t>(impl_->textures.size());

#endif
}
void UiRenderer::setClipMask(bool enabled) {

#if (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    impl_->stencilEnabled = enabled;
    if (!enabled) {
        impl_->stencilInverse = false;
    }

#else
    (void)enabled;

#endif
}
void UiRenderer::drawClipMask(std::span<const UiVertex> vertices,
                              std::span<const std::uint32_t> indices, float translationX,
                              float translationY, const UiTransform* transform,
                              UiClipMaskOperation operation) {

#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)vertices;
    (void)indices;
    (void)translationX;
    (void)translationY;
    (void)transform;
    (void)operation;

#else
    if (!impl_->initialized || vertices.empty() || indices.empty() || impl_->layers.empty() ||
        vertices.size() > UINT32_MAX || indices.size() > UINT32_MAX) {
        return;
    }
    if (!impl_->ensureLayer(impl_->currentLayer) || !impl_->layerDepth.valid()) {
        return;
    }
    if (operation == UiClipMaskOperation::Set || operation == UiClipMaskOperation::SetInverse) {
        if (!impl_->beginPass(impl_->currentLayer, false, true)) {
            return;
        }
        impl_->stencilRef = 1;
        impl_->stencilInverse = operation == UiClipMaskOperation::SetInverse;
    } else {
        impl_->stencilRef = static_cast<std::uint8_t>(std::min(255u, impl_->stencilRef + 1u));
        impl_->stencilInverse = false;
    }
    const auto program = impl_->resources->program(impl_->program);
    const auto sampler = impl_->resources->uniform(impl_->sampler);
    if (program == nullptr || !program->valid() || sampler == nullptr || !sampler->valid()) {
        return;
    }
    const auto vertexCount = static_cast<std::uint32_t>(vertices.size());
    const auto indexCount = static_cast<std::uint32_t>(indices.size());
    if (bgfx::getAvailTransientVertexBuffer(vertexCount, kUiLayout) < vertexCount ||
        bgfx::getAvailTransientIndexBuffer(indexCount, true) < indexCount) {
        return;
    }
    bgfx::TransientVertexBuffer vertexBuffer{};
    bgfx::TransientIndexBuffer indexBuffer{};
    bgfx::allocTransientVertexBuffer(&vertexBuffer, vertexCount, kUiLayout);
    bgfx::allocTransientIndexBuffer(&indexBuffer, indexCount, true);
    if (vertexBuffer.data == nullptr || indexBuffer.data == nullptr) {
        return;
    }
    auto* destination = reinterpret_cast<UiVertex*>(vertexBuffer.data);
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        destination[i] = vertices[i];
        if (transform != nullptr) {
            transform->apply(destination[i].x, destination[i].y);
        }
        destination[i].x += translationX;
        destination[i].y += translationY;
    }
    std::memcpy(indexBuffer.data, indices.data(), indices.size() * sizeof(std::uint32_t));
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t right = impl_->width;
    std::int32_t bottom = impl_->height;
    if (impl_->scissor.enabled) {
        x = std::clamp(impl_->scissor.x, 0, static_cast<std::int32_t>(impl_->width));
        y = std::clamp(impl_->scissor.y, 0, static_cast<std::int32_t>(impl_->height));
        right = std::clamp(impl_->scissor.x + impl_->scissor.width, x,
                           static_cast<std::int32_t>(impl_->width));
        bottom = std::clamp(impl_->scissor.y + impl_->scissor.height, y,
                            static_cast<std::int32_t>(impl_->height));
    }
    if (right <= x || bottom <= y) {
        return;
    }
    std::uint32_t stencil = kUiStencilSet;
    if (operation == UiClipMaskOperation::Intersect) {
        stencil = kUiStencilIntersect | BGFX_STENCIL_FUNC_REF(impl_->stencilRef);
    }
    impl_->applyScissor(x, y, right - x, bottom - y);
    bgfx::setState(BGFX_STATE_MSAA);
    bgfx::setStencil(stencil, stencil);
    bgfx::setTexture(0, sampler->native(), impl_->resources->native(impl_->whiteTexture),
                     BGFX_SAMPLER_UVW_CLAMP);
    bgfx::setVertexBuffer(0, &vertexBuffer);
    bgfx::setIndexBuffer(&indexBuffer, 0, indexCount);
    bgfx::submit(impl_->currentView, program->native());
    impl_->stencilEnabled = true;
    ++impl_->stats.clipMasks;

#endif
}
UiLayerId UiRenderer::pushLayer() {

#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    return 0;

#else
    if (!impl_->initialized || impl_->width == 0 || impl_->height == 0) {
        return 0;
    }
    const UiLayerId layer = impl_->nextLayer++;
    if (!impl_->ensureLayer(layer)) {
        return 0;
    }
    impl_->layerStack.push_back(layer);
    ++impl_->stats.layerPushes;
    if (!impl_->beginPass(layer, true)) {
        impl_->layerStack.pop_back();
        --impl_->stats.layerPushes;
        return 0;
    }
    return layer;

#endif
}
void UiRenderer::compositeLayers(UiLayerId source, UiLayerId destination, bool replace,
                                 std::span<const UiFilter> filters) {

#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)source;
    (void)destination;
    (void)replace;
    (void)filters;

#else
    if (!impl_->initialized || impl_->layers.empty() || source >= impl_->layers.size() ||
        destination >= impl_->layers.size()) {
        return;
    }
    if (!impl_->layers[source].valid()) {
        return;
    }
    ++impl_->stats.layerComposites;
    if (source == destination) {
        const UiLayerId temporary = impl_->nextLayer++;
        if (!impl_->ensureLayer(temporary) || !impl_->beginPass(temporary, true) ||
            !impl_->submitLayerQuad(source, true, 1.0f, 1.0f, true)) {
            return;
        }
        source = temporary;
    }
    float opacity = 1.0f;
    bool complex = false;
    for (const UiFilter& filter : filters) {
        if (filter.kind == UiFilterKind::Opacity) {
            opacity *= std::clamp(filter.opacity, 0.0f, 1.0f);
        } else {
            complex = true;
        }
    }
    const bool canFilter = bgfx::isValid(impl_->filterProgram) && complex;
    const hbg::gfx::TextureHandle originalTexture = impl_->layers[source].texture;
    hbg::gfx::TextureHandle currentTexture = originalTexture;
    int currentWork = -1;
    if (canFilter) {
        for (std::size_t index = 0; index < impl_->filterTargets.size(); ++index) {
            if (!impl_->ensureFilterTarget(index)) {
                return;
            }
        }
        const auto chooseWork = [&](const std::initializer_list<int> excluded) {
            for (int index = 0; index < static_cast<int>(impl_->filterTargets.size()); ++index) {
                bool skip = false;
                for (const int value : excluded) {
                    if (index == value) {
                        skip = true;
                        break;
                    }
                }
                if (!skip) {
                    return index;
                }
            }
            return -1;
        };
        const auto applyPass = [&](const int destinationWork, const float mode, const float sigma,
                                   const float offsetX, const float offsetY,
                                   const std::array<float, 4>& color,
                                   const std::array<float, 16>& matrix) {
            if (destinationWork < 0 ||
                !impl_->submitFilterPass(currentTexture, impl_->filterTargets[destinationWork],
                                         mode, sigma, offsetX, offsetY, color, matrix)) {
                return false;
            }
            currentTexture = impl_->filterTargets[destinationWork].texture;
            currentWork = destinationWork;
            return true;
        };
        static const std::array<float, 16> kIdentityMatrix{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f,
                                                           0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f,
                                                           0.0f, 0.0f, 0.0f, 1.0f};
        const auto applyMaskPass = [&](const int destinationWork,
                                       const hbg::gfx::TextureHandle maskTexture) {
            if (destinationWork < 0 ||
                !impl_->submitFilterPass(currentTexture, impl_->filterTargets[destinationWork],
                                         6.0f, 0.0f, 0.0f, 0.0f, {1.0f, 1.0f, 1.0f, 1.0f},
                                         kIdentityMatrix, maskTexture)) {
                return false;
            }
            currentTexture = impl_->filterTargets[destinationWork].texture;
            currentWork = destinationWork;
            return true;
        };
        for (const UiFilter& filter : filters) {
            switch (filter.kind) {
            case UiFilterKind::Opacity: {
                const std::array<float, 4> color{filter.opacity, filter.opacity, filter.opacity,
                                                 filter.opacity};
                const int next = chooseWork({currentWork});
                if (next < 0 || !applyPass(next, 5.0f, 0.0f, 0.0f, 0.0f, color, kIdentityMatrix)) {
                    return;
                }
                break;
            }
            case UiFilterKind::ColorMatrix: {
                const int next = chooseWork({currentWork});
                if (next < 0 || !applyPass(next, 1.0f, 0.0f, 0.0f, 0.0f, {1.0f, 1.0f, 1.0f, 1.0f},
                                           filter.matrixRows)) {
                    return;
                }
                break;
            }
            case UiFilterKind::Blur: {
                const int horizontal = currentWork < 0 ? 0 : chooseWork({currentWork});
                const int vertical = currentWork < 0 ? 1 : currentWork;
                if (horizontal < 0 || vertical < 0 ||
                    !applyPass(horizontal, 2.0f, filter.sigma, 1.0f / impl_->width, 0.0f,
                               {1.0f, 1.0f, 1.0f, 1.0f}, kIdentityMatrix) ||
                    !applyPass(vertical, 3.0f, filter.sigma, 0.0f, 1.0f / impl_->height,
                               {1.0f, 1.0f, 1.0f, 1.0f}, kIdentityMatrix)) {
                    return;
                }
                break;
            }
            case UiFilterKind::DropShadow: {
                const int shadow = chooseWork({currentWork});
                const int temporary = chooseWork({currentWork, shadow});
                const int output = temporary;
                if (shadow < 0 || temporary < 0 || output < 0) {
                    return;
                }
                const int sourceWork = currentWork;
                if (!applyPass(shadow, 4.0f, 0.0f, filter.offset[0] / impl_->width,
                               filter.offset[1] / impl_->height, filter.color, kIdentityMatrix)) {
                    return;
                }
                if (filter.sigma >= 0.5f) {
                    if (!applyPass(temporary, 2.0f, filter.sigma, 1.0f / impl_->width, 0.0f,
                                   {1.0f, 1.0f, 1.0f, 1.0f}, kIdentityMatrix) ||
                        !applyPass(shadow, 3.0f, filter.sigma, 0.0f, 1.0f / impl_->height,
                                   {1.0f, 1.0f, 1.0f, 1.0f}, kIdentityMatrix)) {
                        return;
                    }
                }
                if (!impl_->submitFilterPass(impl_->filterTargets[shadow].texture,
                                             impl_->filterTargets[output], 0.0f, 0.0f, 0.0f, 0.0f,
                                             {1.0f, 1.0f, 1.0f, 1.0f}, kIdentityMatrix)) {
                    return;
                }
                const hbg::gfx::TextureHandle sourceTexture =
                    sourceWork < 0 ? originalTexture : impl_->filterTargets[sourceWork].texture;
                if (!impl_->submitTextureQuad(sourceTexture, false, 1.0f, 1.0f, true)) {
                    return;
                }
                currentTexture = impl_->filterTargets[output].texture;
                currentWork = output;
                break;
            }
            case UiFilterKind::MaskImage: {
                const auto mask = impl_->textures.find(filter.maskTexture);
                if (mask == impl_->textures.end() || !mask->second.valid()) {
                    return;
                }
                const int next = chooseWork({currentWork});
                if (next < 0) {
                    return;
                }
                if (!applyMaskPass(next, mask->second)) {
                    return;
                }
                break;
            }
            }
        }
    }
    if (!impl_->beginPass(destination, false) ||
        !impl_->submitTextureQuad(currentTexture, replace, canFilter ? 1.0f : opacity, 1.0f,
                                  false)) {
        return;
    }
    const UiLayerId top = impl_->layerStack.empty() ? 0 : impl_->layerStack.back();
    impl_->beginPass(top, false);

#endif
}
UiTextureId UiRenderer::saveLayerAsTexture() {

#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    return 0;

#else
    if (!impl_->initialized || impl_->layers.empty() || !impl_->scissor.enabled) {
        return 0;
    }
    if (!impl_->ensureLayer(impl_->currentLayer)) {
        return 0;
    }
    const UiScissor& scissor = impl_->scissor;
    const std::int32_t x = std::clamp(scissor.x, 0, static_cast<std::int32_t>(impl_->width));
    const std::int32_t y = std::clamp(scissor.y, 0, static_cast<std::int32_t>(impl_->height));
    const std::int32_t right =
        std::clamp(scissor.x + scissor.width, x, static_cast<std::int32_t>(impl_->width));
    const std::int32_t bottom =
        std::clamp(scissor.y + scissor.height, y, static_cast<std::int32_t>(impl_->height));
    if (right <= x || bottom <= y) {
        return 0;
    }
    hbg::gfx::TextureDesc desc;
    desc.width = static_cast<std::uint16_t>(right - x);
    desc.height = static_cast<std::uint16_t>(bottom - y);
    desc.format = hbg::gfx::TextureFormat::RGBA8;
    desc.flags = BGFX_TEXTURE_BLIT_DST | BGFX_SAMPLER_UVW_CLAMP;
    desc.name = "ui.savedLayer";
    const hbg::gfx::TextureHandle texture = impl_->resources->createTexture(desc);
    if (!texture.valid()) {
        return 0;
    }
    const hbg::gfx::TextureHandle source = impl_->layers[impl_->currentLayer].texture;
    if (!impl_->beginPass(impl_->currentLayer, false)) {
        impl_->resources->destroyTexture(texture);
        return 0;
    }
    bgfx::TextureRegion sourceRegion;
    sourceRegion.init(impl_->resources->native(source), static_cast<std::uint16_t>(x),
                      static_cast<std::uint16_t>(y), static_cast<std::uint16_t>(right - x),
                      static_cast<std::uint16_t>(bottom - y));
    bgfx::TextureRegion destinationRegion;
    destinationRegion.init(impl_->resources->native(texture), 0, 0,
                           static_cast<std::uint16_t>(right - x),
                           static_cast<std::uint16_t>(bottom - y));
    bgfx::blit(impl_->currentView, destinationRegion, sourceRegion);
    const UiTextureId id = impl_->nextTexture++;
    impl_->textures.emplace(id, texture);
    ++impl_->stats.savedTextures;
    return id;

#endif
}
UiTextureId UiRenderer::saveLayerAsMaskImage() {

#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    return 0;

#else
    if (!impl_->initialized || impl_->layers.empty() || impl_->width == 0 || impl_->height == 0) {
        return 0;
    }
    if (!impl_->ensureLayer(impl_->currentLayer) || !impl_->layers[impl_->currentLayer].valid()) {
        return 0;
    }
    hbg::gfx::TextureDesc desc;
    desc.width = impl_->width;
    desc.height = impl_->height;
    desc.format = hbg::gfx::TextureFormat::RGBA8;
    desc.flags = BGFX_TEXTURE_BLIT_DST | BGFX_SAMPLER_UVW_CLAMP;
    desc.name = "ui.maskLayer";
    const hbg::gfx::TextureHandle texture = impl_->resources->createTexture(desc);
    if (!texture.valid()) {
        return 0;
    }
    const hbg::gfx::TextureHandle source = impl_->layers[impl_->currentLayer].texture;
    if (!impl_->beginPass(impl_->currentLayer, false)) {
        impl_->resources->destroyTexture(texture);
        return 0;
    }
    bgfx::TextureRegion sourceRegion;
    sourceRegion.init(impl_->resources->native(source), 0, 0, impl_->width, impl_->height);
    bgfx::TextureRegion destinationRegion;
    destinationRegion.init(impl_->resources->native(texture), 0, 0, impl_->width, impl_->height);
    bgfx::blit(impl_->currentView, destinationRegion, sourceRegion);
    const UiTextureId id = impl_->nextTexture++;
    impl_->textures.emplace(id, texture);
    ++impl_->stats.maskImages;
    return id;

#endif
}
void UiRenderer::popLayer() {

#if (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    if (!impl_->initialized || impl_->layerStack.empty()) {
        return;
    }
    impl_->layerStack.pop_back();
    const UiLayerId top = impl_->layerStack.empty() ? 0 : impl_->layerStack.back();
    impl_->beginPass(top, false);

#endif
}
void UiRenderer::endFrame() {

#if (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    if (!impl_->initialized || impl_->layers.empty() || !impl_->layers[0].valid()) {
        return;
    }
    impl_->layerStack.clear();
    impl_->nextLayer = 1;
    impl_->currentLayer = 0;
    impl_->stencilEnabled = false;
    impl_->currentView = kUiPresentView;
    bgfx::setViewName(kUiPresentView, "RmlUi");
    bgfx::setViewMode(kUiPresentView, bgfx::ViewMode::Sequential);
    bgfx::setViewClear(kUiPresentView, BGFX_CLEAR_NONE, 0x00000000, 1.0f, 0);
    bgfx::setViewRect(kUiPresentView, 0, 0, impl_->width, impl_->height);
    bgfx::setViewTransform(kUiPresentView, nullptr, impl_->projection.data());
    bgfx::setScissor(0, 0, impl_->width, impl_->height);
    bgfx::touch(kUiPresentView);
    if (impl_->gpuMarker != nullptr && impl_->gpuMarker->mark("Present")) {
        bgfx::setMarker("Present");
    }
    impl_->submitLayerQuad(0, false, 1.0f, 1.0f, true);

#endif
}
UiTextureId UiRenderer::createTexture(std::span<const std::uint8_t> rgba, std::uint16_t width,
                                      std::uint16_t height) {

#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)rgba;
    (void)width;
    (void)height;
    return 0;

#else
    if (!impl_->initialized || impl_->resources == nullptr || width == 0 || height == 0 ||
        rgba.empty()) {
        return 0;
    }
    hbg::gfx::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = hbg::gfx::TextureFormat::RGBA8;
    desc.flags = BGFX_SAMPLER_UVW_CLAMP;
    desc.data = rgba.data();
    desc.dataSize = static_cast<std::uint32_t>(rgba.size());
    desc.name = "ui.texture";
    const hbg::gfx::TextureHandle handle = impl_->resources->createTexture(desc);
    if (!handle.valid()) {
        return 0;
    }
    const UiTextureId id = impl_->nextTexture++;
    impl_->textures.emplace(id, handle);
    return id;

#endif
}
UiTextureId UiRenderer::createTextureFromEncoded(std::span<const std::uint8_t> encoded,
                                                 std::uint16_t& width, std::uint16_t& height) {

#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)encoded;
    (void)width;
    (void)height;
    return 0;

#else
    width = 0;
    height = 0;
    if (!impl_->initialized || impl_->resources == nullptr || encoded.empty() ||
        encoded.size() > UINT32_MAX) {
        return 0;
    }
    bx::DefaultAllocator allocator;
    bx::Error parseError;
    bimg::ImageContainer* image =
        bimg::imageParse(&allocator, encoded.data(), static_cast<std::uint32_t>(encoded.size()),
                         bimg::TextureFormat::RGBA8, &parseError);
    if (image == nullptr) {
        return 0;
    }
    const std::uint64_t pixelCount =
        static_cast<std::uint64_t>(image->m_width) * static_cast<std::uint64_t>(image->m_height);
    if (image->m_width == 0 || image->m_height == 0 || image->m_width > UINT16_MAX ||
        image->m_height > UINT16_MAX || pixelCount > UINT32_MAX / 4 ||
        image->m_size < pixelCount * 4) {
        bimg::imageFree(image);
        return 0;
    }
    const auto* pixels = static_cast<const std::uint8_t*>(image->m_data);
    const std::size_t pixelBytes = static_cast<std::size_t>(pixelCount) * 4;
    const UiTextureId texture = createTexture(std::span<const std::uint8_t>(pixels, pixelBytes),
                                              static_cast<std::uint16_t>(image->m_width),
                                              static_cast<std::uint16_t>(image->m_height));
    if (texture != 0) {
        width = static_cast<std::uint16_t>(image->m_width);
        height = static_cast<std::uint16_t>(image->m_height);
    }
    bimg::imageFree(image);
    return texture;

#endif
}
void UiRenderer::destroyTexture(UiTextureId texture) {

#if (defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    if (!impl_->initialized || impl_->resources == nullptr || texture == 0) {
        return;
    }
    const auto found = impl_->textures.find(texture);
    if (found == impl_->textures.end()) {
        return;
    }
    if (found->second.valid()) {
        impl_->resources->destroyTexture(found->second);
    }
    impl_->textures.erase(found);

#else
    (void)texture;

#endif
}
const UiFrameStats& UiRenderer::lastFrameStats() const noexcept { return impl_->stats; }
} // namespace hbn::render
