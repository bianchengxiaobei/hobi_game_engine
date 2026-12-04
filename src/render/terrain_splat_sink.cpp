// Embedded by dynamic_mesh_sink.cpp; standalone compilation is intentionally empty.
#if defined(HBN_TERRAIN_SPLAT_SINK_EMBED)
#include <hbn/render/terrain_splat_sink.hpp>

#include <hbn/render/render_device.hpp>

#include "terrain_splat_shaders.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <bgfx/bgfx.h>
#include <gfx/buffer.h>
#include <gfx/resource_manager.h>
#include <gfx/texture.h>
#include <render/passes/forward_renderer.h>
#endif

namespace hbn::render {
namespace {

bool terrainSplatFail(std::string* error, const char* message) {
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)

bool selectTerrainSplatShaderBlobs(const std::uint8_t*& vertex, std::uint32_t& vertexSize,
                                   const std::uint8_t*& fragment,
                                   std::uint32_t& fragmentSize) noexcept {
    switch (bgfx::getRendererType()) {
    case bgfx::RendererType::Direct3D11:
        vertex = shaders::kTerrainSplatVertexDxbc;
        vertexSize = static_cast<std::uint32_t>(shaders::kTerrainSplatVertexDxbcSize);
        fragment = shaders::kTerrainSplatFragmentDxbc;
        fragmentSize = static_cast<std::uint32_t>(shaders::kTerrainSplatFragmentDxbcSize);
        return true;
    case bgfx::RendererType::Vulkan:
        vertex = shaders::kTerrainSplatVertexSpirv;
        vertexSize = static_cast<std::uint32_t>(shaders::kTerrainSplatVertexSpirvSize);
        fragment = shaders::kTerrainSplatFragmentSpirv;
        fragmentSize = static_cast<std::uint32_t>(shaders::kTerrainSplatFragmentSpirvSize);
        return true;
    default:
        return false;
    }
}

struct SplatVertex {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float nx = 0.0f;
    float ny = 1.0f;
    float nz = 0.0f;
    float u = 0.0f;
    float v = 0.0f;
};

bool validateChunk(const TerrainSplatChunkDesc& desc, std::string* error) {
    if (desc.positions.empty()) {
        return terrainSplatFail(error, "terrain splat chunk requires positions");
    }
    if (desc.normals.size() != desc.positions.size() || desc.uvs.size() != desc.positions.size()) {
        return terrainSplatFail(error, "terrain splat normals/uvs must match the position count");
    }
    if (desc.indices.empty() || desc.indices.size() % 3 != 0) {
        return terrainSplatFail(error, "terrain splat indices must contain complete triangles");
    }
    for (const std::uint32_t index : desc.indices) {
        if (index >= desc.positions.size()) {
            return terrainSplatFail(error, "terrain splat index is outside the position range");
        }
    }
    if (desc.weightWidth == 0 || desc.weightHeight == 0 ||
        desc.weights.size() != static_cast<std::size_t>(desc.weightWidth) * desc.weightHeight * 4) {
        return terrainSplatFail(error, "terrain splat weight map is invalid");
    }
    return true;
}

class HbgTerrainSplatSink final : public TerrainSplatSink {
  public:
    HbgTerrainSplatSink(hbg::render::ForwardRenderer& renderer,
                        hbg::gfx::ResourceManager& resources)
        : renderer_(&renderer), resources_(&resources) {}

    ~HbgTerrainSplatSink() override { shutdown(); }

    bool initialize(std::string* error) {
        const std::uint8_t* vertexData = nullptr;
        const std::uint8_t* fragmentData = nullptr;
        std::uint32_t vertexSize = 0;
        std::uint32_t fragmentSize = 0;
        if (!selectTerrainSplatShaderBlobs(vertexData, vertexSize, fragmentData, fragmentSize)) {
            return terrainSplatFail(error,
                                    "terrain splat shaders are unavailable for this renderer");
        }
        program_ = resources_->createProgram(vertexData, vertexSize, fragmentData, fragmentSize,
                                             "hbn.terrain_splat");
        if (!program_.valid()) {
            return terrainSplatFail(error, "failed to create terrain splat program");
        }
        viewProjection_ = bgfx::createUniform("u_terrainViewProj", bgfx::UniformType::Mat4);
        tiling_ = bgfx::createUniform("u_terrainTiling", bgfx::UniformType::Vec4);
        light_ = bgfx::createUniform("u_terrainLight", bgfx::UniformType::Vec4);
        for (std::size_t index = 0; index < samplers_.size(); ++index) {
            const std::string name = "s_terrainLayer" + std::to_string(index);
            samplers_[index] = bgfx::createUniform(name.c_str(), bgfx::UniformType::Sampler);
            const std::string normalName = "s_terrainNormal" + std::to_string(index);
            normalSamplers_[index] =
                bgfx::createUniform(normalName.c_str(), bgfx::UniformType::Sampler);
        }
        weightsSampler_ = bgfx::createUniform("s_terrainWeights", bgfx::UniformType::Sampler);
        if (!bgfx::isValid(viewProjection_) || !bgfx::isValid(tiling_) || !bgfx::isValid(light_) ||
            !bgfx::isValid(weightsSampler_)) {
            shutdown();
            return terrainSplatFail(error, "failed to create terrain splat uniforms");
        }
        for (std::size_t index = 0; index < samplers_.size(); ++index) {
            if (!bgfx::isValid(samplers_[index]) || !bgfx::isValid(normalSamplers_[index])) {
                shutdown();
                return terrainSplatFail(error, "failed to create terrain splat layer sampler");
            }
        }
        layout_.position().normal().texCoord0().end();
        renderer_->setExternalTerrainSplatPassCallback(
            [this](const hbg::render::ExternalTerrainSplatPassContext& context) {
                render(context);
            });
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    bool configure(const std::span<const TerrainSplatLayer> layers, std::string* error) override {
        if (layers.empty() || layers.size() > 4) {
            return terrainSplatFail(error, "terrain splat requires 1..4 layers");
        }
        for (const TerrainSplatLayer& layer : layers) {
            if (layer.width == 0 || layer.height == 0 ||
                layer.albedo.size() != static_cast<std::size_t>(layer.width) * layer.height * 4) {
                return terrainSplatFail(error, "terrain splat layer image is invalid");
            }
            if (!layer.normal.empty() &&
                layer.normal.size() != static_cast<std::size_t>(layer.width) * layer.height * 4) {
                return terrainSplatFail(error, "terrain splat layer normal image is invalid");
            }
            if (!(layer.tiling > 0.0f) || !std::isfinite(layer.tiling)) {
                return terrainSplatFail(error, "terrain splat layer tiling is invalid");
            }
        }
        releaseLayers();
        for (std::size_t index = 0; index < 4; ++index) {
            const TerrainSplatLayer& source = layers[std::min(index, layers.size() - 1)];
            hbg::gfx::TextureDesc desc;
            desc.width = static_cast<std::uint16_t>(source.width);
            desc.height = static_cast<std::uint16_t>(source.height);
            desc.format = hbg::gfx::TextureFormat::RGBA8;
            desc.data = source.albedo.data();
            desc.dataSize = static_cast<std::uint32_t>(source.albedo.size());
            desc.name = "terrain_splat.layer" + std::to_string(index);
            layerTextures_[index] = resources_->createTexture(desc);
            if (!layerTextures_[index].valid()) {
                releaseLayers();
                return terrainSplatFail(error, "failed to create terrain splat layer texture");
            }
            const std::array<std::uint8_t, 4> flatNormal{128, 128, 255, 255};
            hbg::gfx::TextureDesc normalDesc = desc;
            normalDesc.data = source.normal.empty() ? flatNormal.data() : source.normal.data();
            normalDesc.dataSize = source.normal.empty()
                                      ? static_cast<std::uint32_t>(flatNormal.size())
                                      : static_cast<std::uint32_t>(source.normal.size());
            normalDesc.name = "terrain_splat.normal" + std::to_string(index);
            normalTextures_[index] = resources_->createTexture(normalDesc);
            if (!normalTextures_[index].valid()) {
                releaseLayers();
                return terrainSplatFail(error, "failed to create terrain splat normal texture");
            }
            layerTiling_[index] = source.tiling;
        }
        configured_ = true;
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    void setLight(const Vec3 direction, const float ambient) noexcept override {
        lightDirection_ = direction;
        ambient_ = std::clamp(ambient, 0.0f, 1.0f);
    }

    bool createChunk(const std::uint64_t handle, const TerrainSplatChunkDesc& desc,
                     std::string* error) override {
        if (handle == 0) {
            return terrainSplatFail(error, "terrain splat chunk handle must be non-zero");
        }
        if (chunks_.contains(handle)) {
            return terrainSplatFail(error, "terrain splat chunk handle is already registered");
        }
        if (!validateChunk(desc, error)) {
            return false;
        }
        Chunk chunk;
        chunk.handle = handle;
        if (!upload(chunk, desc, error)) {
            destroyChunkBuffers(chunk);
            return false;
        }
        chunks_.emplace(handle, std::move(chunk));
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    bool updateChunk(const std::uint64_t handle, const TerrainSplatChunkDesc& desc,
                     std::string* error) override {
        const auto found = chunks_.find(handle);
        if (found == chunks_.end()) {
            return terrainSplatFail(error, "terrain splat chunk handle is not registered");
        }
        if (!validateChunk(desc, error) || !upload(found->second, desc, error)) {
            return false;
        }
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    void destroyChunk(const std::uint64_t handle) noexcept override {
        const auto found = chunks_.find(handle);
        if (found == chunks_.end()) {
            return;
        }
        destroyChunkBuffers(found->second);
        chunks_.erase(found);
    }

    TerrainSplatStats stats() const noexcept override { return stats_; }

  private:
    struct Chunk {
        std::uint64_t handle = 0;
        hbg::gfx::BufferHandle vertexBuffer;
        hbg::gfx::BufferHandle indexBuffer;
        hbg::gfx::TextureHandle weightTexture;
        std::uint32_t vertexCapacity = 0;
        std::uint32_t indexCapacity = 0;
        std::uint32_t vertexCount = 0;
        std::uint32_t indexCount = 0;
        std::uint32_t weightWidth = 0;
        std::uint32_t weightHeight = 0;
    };

    void shutdown() noexcept {
        if (renderer_ != nullptr) {
            renderer_->setExternalTerrainSplatPassCallback({});
        }
        for (auto& [handle, chunk] : chunks_) {
            (void)handle;
            destroyChunkBuffers(chunk);
        }
        chunks_.clear();
        releaseLayers();
        if (resources_ != nullptr && program_.valid()) {
            resources_->destroyProgram(program_);
        }
        for (std::size_t index = 0; index < samplers_.size(); ++index) {
            if (bgfx::isValid(samplers_[index])) {
                bgfx::destroy(samplers_[index]);
            }
            if (bgfx::isValid(normalSamplers_[index])) {
                bgfx::destroy(normalSamplers_[index]);
            }
            samplers_[index] = {};
            normalSamplers_[index] = {};
        }
        if (bgfx::isValid(weightsSampler_)) {
            bgfx::destroy(weightsSampler_);
        }
        if (bgfx::isValid(viewProjection_)) {
            bgfx::destroy(viewProjection_);
        }
        if (bgfx::isValid(tiling_)) {
            bgfx::destroy(tiling_);
        }
        if (bgfx::isValid(light_)) {
            bgfx::destroy(light_);
        }
        weightsSampler_ = {};
        viewProjection_ = {};
        tiling_ = {};
        light_ = {};
        program_ = {};
        configured_ = false;
        stats_ = {};
        renderer_ = nullptr;
        resources_ = nullptr;
    }

    void releaseLayers() noexcept {
        if (resources_ == nullptr) {
            return;
        }
        for (hbg::gfx::TextureHandle& texture : layerTextures_) {
            if (texture.valid()) {
                resources_->destroyTexture(texture);
            }
            texture = {};
        }
        for (hbg::gfx::TextureHandle& texture : normalTextures_) {
            if (texture.valid()) {
                resources_->destroyTexture(texture);
            }
            texture = {};
        }
        configured_ = false;
    }

    void destroyChunkBuffers(Chunk& chunk) noexcept {
        if (resources_ == nullptr) {
            return;
        }
        if (chunk.weightTexture.valid()) {
            resources_->destroyTexture(chunk.weightTexture);
        }
        if (chunk.indexBuffer.valid()) {
            resources_->destroyBuffer(chunk.indexBuffer);
        }
        if (chunk.vertexBuffer.valid()) {
            resources_->destroyBuffer(chunk.vertexBuffer);
        }
        chunk = {};
    }

    bool upload(Chunk& chunk, const TerrainSplatChunkDesc& desc, std::string* error) {
        std::vector<SplatVertex> vertices(desc.positions.size());
        for (std::size_t index = 0; index < desc.positions.size(); ++index) {
            const Vec3& position = desc.positions[index];
            const Vec3& normal = desc.normals[index];
            const Vec2& uv = desc.uvs[index];
            vertices[index] = SplatVertex{position.x, position.y, position.z, normal.x,
                                          normal.y,   normal.z,   uv.x,       uv.y};
        }

        const auto vertexCount = static_cast<std::uint32_t>(vertices.size());
        const auto indexCount = static_cast<std::uint32_t>(desc.indices.size());
        const bool recreate = !chunk.vertexBuffer.valid() || !chunk.indexBuffer.valid() ||
                              vertexCount > chunk.vertexCapacity ||
                              indexCount > chunk.indexCapacity;
        if (recreate) {
            destroyChunkBuffers(chunk);
            chunk.handle = 0;
            hbg::gfx::BufferDesc vertexDesc;
            vertexDesc.type = hbg::gfx::BufferType::DynamicVertex;
            vertexDesc.data = vertices.data();
            vertexDesc.size = static_cast<std::uint32_t>(vertices.size() * sizeof(SplatVertex));
            vertexDesc.count = vertexCount;
            vertexDesc.layout = &layout_;
            vertexDesc.name = "terrain_splat.vb";
            chunk.vertexBuffer = resources_->createBuffer(vertexDesc);
            hbg::gfx::BufferDesc indexDesc;
            indexDesc.type = hbg::gfx::BufferType::DynamicIndex;
            indexDesc.data = desc.indices.data();
            indexDesc.size =
                static_cast<std::uint32_t>(desc.indices.size() * sizeof(std::uint32_t));
            indexDesc.count = indexCount;
            indexDesc.flags = BGFX_BUFFER_INDEX32;
            indexDesc.name = "terrain_splat.ib";
            chunk.indexBuffer = resources_->createBuffer(indexDesc);
            if (!chunk.vertexBuffer.valid() || !chunk.indexBuffer.valid()) {
                return terrainSplatFail(error, "failed to create terrain splat geometry buffers");
            }
            chunk.vertexCapacity = vertexCount;
            chunk.indexCapacity = indexCount;
        } else {
            if (!resources_->updateBuffer(
                    chunk.vertexBuffer, vertices.data(),
                    static_cast<std::uint32_t>(vertices.size() * sizeof(SplatVertex))) ||
                !resources_->updateBuffer(
                    chunk.indexBuffer, desc.indices.data(),
                    static_cast<std::uint32_t>(desc.indices.size() * sizeof(std::uint32_t)))) {
                return terrainSplatFail(error, "failed to update terrain splat geometry buffers");
            }
        }

        const bool recreateWeights = !chunk.weightTexture.valid() ||
                                     chunk.weightWidth != desc.weightWidth ||
                                     chunk.weightHeight != desc.weightHeight;
        if (recreateWeights) {
            if (chunk.weightTexture.valid()) {
                resources_->destroyTexture(chunk.weightTexture);
                chunk.weightTexture = {};
            }
            hbg::gfx::TextureDesc textureDesc;
            textureDesc.width = static_cast<std::uint16_t>(desc.weightWidth);
            textureDesc.height = static_cast<std::uint16_t>(desc.weightHeight);
            textureDesc.format = hbg::gfx::TextureFormat::RGBA8;
            textureDesc.flags = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
            textureDesc.data = desc.weights.data();
            textureDesc.dataSize = static_cast<std::uint32_t>(desc.weights.size());
            textureDesc.name = "terrain_splat.weights";
            chunk.weightTexture = resources_->createTexture(textureDesc);
            if (!chunk.weightTexture.valid()) {
                return terrainSplatFail(error, "failed to create terrain splat weight texture");
            }
            chunk.weightWidth = desc.weightWidth;
            chunk.weightHeight = desc.weightHeight;
        } else if (!resources_->updateTexture(chunk.weightTexture, desc.weights.data(),
                                              static_cast<std::uint32_t>(desc.weights.size()),
                                              static_cast<std::uint16_t>(desc.weightWidth),
                                              static_cast<std::uint16_t>(desc.weightHeight),
                                              static_cast<std::uint16_t>(desc.weightWidth * 4))) {
            return terrainSplatFail(error, "failed to update terrain splat weight texture");
        }

        chunk.handle = 0;
        chunk.vertexCount = vertexCount;
        chunk.indexCount = indexCount;
        stats_.lastVertexCount = vertexCount;
        stats_.lastIndexCount = indexCount;
        return true;
    }

    void render(const hbg::render::ExternalTerrainSplatPassContext& context) noexcept {
        if (!configured_ || !program_.valid() || !bgfx::isValid(viewProjection_)) {
            return;
        }
        const float lightDirection[4] = {lightDirection_.x, lightDirection_.y, lightDirection_.z,
                                         0.0f};
        bgfx::setUniform(viewProjection_, context.viewProjection.data());
        bgfx::setUniform(tiling_, layerTiling_.data());
        float lightData[4] = {lightDirection[0], lightDirection[1], lightDirection[2], ambient_};
        bgfx::setUniform(light_, lightData);
        for (const auto& [handle, chunk] : chunks_) {
            (void)handle;
            if (chunk.vertexCount == 0 || !chunk.vertexBuffer.valid() ||
                !chunk.indexBuffer.valid() || !chunk.weightTexture.valid()) {
                continue;
            }
            context.encoder.setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A |
                                     BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_MSAA);
            for (std::size_t index = 0; index < layerTextures_.size(); ++index) {
                if (layerTextures_[index].valid()) {
                    bgfx::setTexture(static_cast<std::uint8_t>(index), samplers_[index],
                                     resources_->native(layerTextures_[index]));
                }
                if (normalTextures_[index].valid()) {
                    bgfx::setTexture(static_cast<std::uint8_t>(5 + index), normalSamplers_[index],
                                     resources_->native(normalTextures_[index]));
                }
            }
            bgfx::setTexture(4, weightsSampler_, resources_->native(chunk.weightTexture));
            context.encoder.setVertexBuffer(0, chunk.vertexBuffer);
            context.encoder.setIndexBuffer(chunk.indexBuffer, 0, chunk.indexCount);
            context.encoder.submit(context.viewId, program_);
            ++stats_.drawCalls;
        }
        stats_.chunks = chunks_.size();
    }

    hbg::render::ForwardRenderer* renderer_ = nullptr;
    hbg::gfx::ResourceManager* resources_ = nullptr;
    std::unordered_map<std::uint64_t, Chunk> chunks_;
    std::array<hbg::gfx::TextureHandle, 4> layerTextures_{};
    std::array<hbg::gfx::TextureHandle, 4> normalTextures_{};
    hbg::gfx::VertexLayout layout_;
    hbg::gfx::ProgramHandle program_;
    bgfx::UniformHandle viewProjection_{};
    bgfx::UniformHandle tiling_{};
    bgfx::UniformHandle light_{};
    std::array<bgfx::UniformHandle, 4> samplers_{};
    std::array<bgfx::UniformHandle, 4> normalSamplers_{};
    bgfx::UniformHandle weightsSampler_{};
    std::array<float, 4> layerTiling_{1.0f, 1.0f, 1.0f, 1.0f};
    Vec3 lightDirection_{0.45f, 0.85f, 0.25f};
    float ambient_ = 0.35f;
    TerrainSplatStats stats_{};
    bool configured_ = false;
};

#endif

} // namespace

std::unique_ptr<TerrainSplatSink> makeTerrainSplatSink(RenderDevice& device, std::string* error) {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    if (!device.initialized()) {
        terrainSplatFail(error, "terrain splat sink requires an initialized render device");
        return nullptr;
    }
    auto* renderer = device.forwardRenderer();
    auto* resources = device.resources();
    if (renderer == nullptr || resources == nullptr) {
        terrainSplatFail(error, "terrain splat sink requires a GPU renderer");
        return nullptr;
    }
    auto sink = std::make_unique<HbgTerrainSplatSink>(*renderer, *resources);
    if (!sink->initialize(error)) {
        return nullptr;
    }
    return sink;
#else
    (void)device;
    terrainSplatFail(error, "terrain splat sink requires a GPU renderer");
    return nullptr;
#endif
}

} // namespace hbn::render

#endif // HBN_TERRAIN_SPLAT_SINK_EMBED
