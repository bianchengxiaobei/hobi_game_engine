#include <hbn/render/dynamic_mesh_sink.hpp>

#include <hbn/render/render_device.hpp>

#include "debug_shaders.hpp"

#include <algorithm>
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

bool validateIndices(const DynamicMeshDesc& desc, std::string* error, const bool requireNonEmpty) {
    if (requireNonEmpty && desc.positions.empty()) {
        return fail(error, "dynamic mesh requires positions");
    }
    if (desc.indices.empty()) {
        return fail(error, "dynamic mesh requires indices");
    }
    if (desc.indices.size() % 3 != 0) {
        return fail(error, "dynamic mesh indices must contain complete triangles");
    }
    if (!desc.normals.empty() && desc.normals.size() != desc.positions.size()) {
        return fail(error, "dynamic mesh normals must match the position count");
    }
    if (!desc.previousPositions.empty() && desc.previousPositions.size() != desc.positions.size()) {
        return fail(error, "dynamic mesh previous positions must match the position count");
    }
    for (const std::uint32_t index : desc.indices) {
        if (index >= desc.positions.size()) {
            return fail(error, "dynamic mesh index is outside the position range");
        }
    }
    return true;
}

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)

struct DynamicVertex {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    std::uint32_t color = 0xffffffffu;
};

std::uint8_t colorByte(const float value) noexcept {
    return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

std::uint32_t normalColor(const Vec3& normal) noexcept {
    return static_cast<std::uint32_t>(colorByte(0.5f + normal.x * 0.5f)) |
           (static_cast<std::uint32_t>(colorByte(0.5f + normal.y * 0.5f)) << 8u) |
           (static_cast<std::uint32_t>(colorByte(0.5f + normal.z * 0.5f)) << 16u) |
           (static_cast<std::uint32_t>(0xffu) << 24u);
}

Bounds computeBounds(const std::span<const Vec3> positions) noexcept {
    Bounds bounds;
    if (positions.empty()) {
        return bounds;
    }
    bounds.min = bounds.max = positions.front();
    for (const Vec3& position : positions) {
        bounds.min.x = std::min(bounds.min.x, position.x);
        bounds.min.y = std::min(bounds.min.y, position.y);
        bounds.min.z = std::min(bounds.min.z, position.z);
        bounds.max.x = std::max(bounds.max.x, position.x);
        bounds.max.y = std::max(bounds.max.y, position.y);
        bounds.max.z = std::max(bounds.max.z, position.z);
    }
    return bounds;
}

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

class HbgDynamicMeshSink final : public DynamicMeshSink {
  public:
    HbgDynamicMeshSink(hbg::render::ForwardRenderer& renderer, hbg::gfx::ResourceManager& resources)
        : renderer_(&renderer), resources_(&resources) {}

    ~HbgDynamicMeshSink() override { shutdown(); }

    bool initialize(std::string* error) {
        const std::uint8_t* vertexData = nullptr;
        const std::uint8_t* fragmentData = nullptr;
        std::uint32_t vertexSize = 0;
        std::uint32_t fragmentSize = 0;
        if (!selectShaderBlobs(vertexData, vertexSize, fragmentData, fragmentSize)) {
            return fail(error, "dynamic mesh shaders are unavailable for this renderer");
        }

        program_ = resources_->createProgram(vertexData, vertexSize, fragmentData, fragmentSize,
                                             "hbn.dynamic_mesh");
        if (!program_.valid()) {
            return fail(error, "failed to create dynamic mesh program");
        }
        viewProjection_ = bgfx::createUniform("u_debugViewProj", bgfx::UniformType::Mat4);
        if (!bgfx::isValid(viewProjection_)) {
            resources_->destroyProgram(program_);
            program_ = {};
            return fail(error, "failed to create dynamic mesh uniform");
        }

        layout_.position().color0().end();
        renderer_->setExternalDynamicMeshPassCallback(
            [this](const hbg::render::ExternalDynamicMeshPassContext& context) {
                render(context);
            });
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    bool create(const std::uint64_t handle, const DynamicMeshDesc& desc,
                std::string* error) override {
        if (handle == 0) {
            return fail(error, "dynamic mesh handle must be non-zero");
        }
        if (entries_.contains(handle)) {
            return fail(error, "dynamic mesh handle is already registered");
        }
        if (!validateIndices(desc, error, true)) {
            return false;
        }

        Entry entry;
        entry.handle = handle;
        if (!upload(entry, desc, error)) {
            destroyBuffers(entry);
            return false;
        }
        entries_.emplace(handle, std::move(entry));
        ++stats_.liveMeshes;
        ++stats_.created;
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    bool update(const std::uint64_t handle, const DynamicMeshDesc& desc,
                std::string* error) override {
        const auto found = entries_.find(handle);
        if (found == entries_.end()) {
            return fail(error, "dynamic mesh handle is not registered");
        }
        if (!validateIndices(desc, error, true)) {
            return false;
        }
        if (!upload(found->second, desc, error)) {
            return false;
        }
        ++stats_.updated;
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    void destroy(const std::uint64_t handle) override {
        const auto found = entries_.find(handle);
        if (found == entries_.end()) {
            return;
        }
        destroyBuffers(found->second);
        entries_.erase(found);
        --stats_.liveMeshes;
        ++stats_.destroyed;
    }

    DynamicMeshStats stats() const noexcept override { return stats_; }

  private:
    struct Entry {
        std::uint64_t handle = 0;
        hbg::gfx::BufferHandle vertexBuffer;
        hbg::gfx::BufferHandle indexBuffer;
        std::uint32_t vertexCapacity = 0;
        std::uint32_t indexCapacity = 0;
        std::uint32_t vertexCount = 0;
        std::uint32_t indexCount = 0;
        std::vector<Vec3> previousPositions;
        Bounds bounds;
        bool doubleSided = true;
        bool castShadows = true;
        bool receiveShadows = true;
        asset::AssetGuid material{};
    };

    void shutdown() noexcept {
        if (renderer_ != nullptr) {
            renderer_->setExternalDynamicMeshPassCallback({});
        }
        for (auto& [handle, entry] : entries_) {
            (void)handle;
            destroyBuffers(entry);
        }
        entries_.clear();
        stats_ = {};
        if (resources_ != nullptr && program_.valid()) {
            resources_->destroyProgram(program_);
        }
        if (bgfx::isValid(viewProjection_)) {
            bgfx::destroy(viewProjection_);
        }
        program_ = {};
        viewProjection_ = BGFX_INVALID_HANDLE;
        renderer_ = nullptr;
        resources_ = nullptr;
    }

    void destroyBuffers(Entry& entry) noexcept {
        if (resources_ == nullptr) {
            return;
        }
        if (entry.indexBuffer.valid()) {
            resources_->destroyBuffer(entry.indexBuffer);
        }
        if (entry.vertexBuffer.valid()) {
            resources_->destroyBuffer(entry.vertexBuffer);
        }
        entry.vertexBuffer = {};
        entry.indexBuffer = {};
        entry.vertexCapacity = 0;
        entry.indexCapacity = 0;
    }

    bool createVertexBuffer(Entry& entry, const std::span<const DynamicVertex> vertices,
                            std::string* error) {
        hbg::gfx::BufferDesc desc;
        desc.type = hbg::gfx::BufferType::DynamicVertex;
        desc.data = vertices.data();
        desc.size = static_cast<std::uint32_t>(vertices.size() * sizeof(DynamicVertex));
        desc.count = static_cast<std::uint32_t>(vertices.size());
        desc.layout = &layout_;
        desc.name = "dynamic_mesh.vb";
        entry.vertexBuffer = resources_->createBuffer(desc);
        if (!entry.vertexBuffer.valid()) {
            return fail(error, "failed to create dynamic mesh vertex buffer");
        }
        entry.vertexCapacity = static_cast<std::uint32_t>(vertices.size());
        return true;
    }

    bool createIndexBuffer(Entry& entry, const std::span<const std::uint32_t> indices,
                           std::string* error) {
        hbg::gfx::BufferDesc desc;
        desc.type = hbg::gfx::BufferType::DynamicIndex;
        desc.data = indices.data();
        desc.size = static_cast<std::uint32_t>(indices.size() * sizeof(std::uint32_t));
        desc.count = static_cast<std::uint32_t>(indices.size());
        desc.flags = BGFX_BUFFER_INDEX32;
        desc.name = "dynamic_mesh.ib";
        entry.indexBuffer = resources_->createBuffer(desc);
        if (!entry.indexBuffer.valid()) {
            return fail(error, "failed to create dynamic mesh index buffer");
        }
        entry.indexCapacity = static_cast<std::uint32_t>(indices.size());
        return true;
    }

    bool upload(Entry& entry, const DynamicMeshDesc& desc, std::string* error) {
        if (resources_ == nullptr) {
            return fail(error, "dynamic mesh sink has no GPU resources");
        }

        std::vector<DynamicVertex> vertices;
        vertices.resize(desc.positions.size());
        for (std::size_t index = 0; index < desc.positions.size(); ++index) {
            const Vec3& position = desc.positions[index];
            vertices[index].x = position.x;
            vertices[index].y = position.y;
            vertices[index].z = position.z;
            vertices[index].color =
                desc.normals.empty() ? 0xffb0b8c0u : normalColor(desc.normals[index]);
        }

        const auto vertexCount = static_cast<std::uint32_t>(vertices.size());
        const auto indexCount = static_cast<std::uint32_t>(desc.indices.size());
        const bool recreate = !entry.vertexBuffer.valid() || !entry.indexBuffer.valid() ||
                              vertexCount > entry.vertexCapacity ||
                              indexCount > entry.indexCapacity;
        if (recreate) {
            destroyBuffers(entry);
            if (!createVertexBuffer(entry, vertices, error)) {
                destroyBuffers(entry);
                return false;
            }
            if (!createIndexBuffer(entry, desc.indices, error)) {
                destroyBuffers(entry);
                return false;
            }
        } else {
            if (!resources_->updateBuffer(
                    entry.vertexBuffer, vertices.data(),
                    static_cast<std::uint32_t>(vertices.size() * sizeof(DynamicVertex)))) {
                return fail(error, "failed to update dynamic mesh vertex buffer");
            }
            if (!resources_->updateBuffer(
                    entry.indexBuffer, desc.indices.data(),
                    static_cast<std::uint32_t>(desc.indices.size() * sizeof(std::uint32_t)))) {
                return fail(error, "failed to update dynamic mesh index buffer");
            }
        }

        entry.vertexCount = vertexCount;
        entry.indexCount = indexCount;
        entry.previousPositions.assign(desc.previousPositions.begin(),
                                       desc.previousPositions.end());
        entry.bounds = desc.bounds.valid() ? desc.bounds : computeBounds(desc.positions);
        entry.doubleSided = desc.doubleSided;
        entry.castShadows = desc.castShadows;
        entry.receiveShadows = desc.receiveShadows;
        entry.material = desc.material;
        stats_.lastVertexCount = vertexCount;
        stats_.lastIndexCount = indexCount;
        return true;
    }

    void render(const hbg::render::ExternalDynamicMeshPassContext& context) noexcept {
        if (!program_.valid() || !bgfx::isValid(viewProjection_)) {
            return;
        }
        for (const auto& [handle, entry] : entries_) {
            (void)handle;
            if (entry.indexCount == 0 || !entry.vertexBuffer.valid() ||
                !entry.indexBuffer.valid()) {
                continue;
            }
            const std::uint64_t state = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A |
                                        BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LEQUAL |
                                        BGFX_STATE_MSAA |
                                        (entry.doubleSided ? 0ull : BGFX_STATE_CULL_CW);
            context.encoder.setState(state);
            bgfx::setUniform(viewProjection_, context.viewProjection.data());
            context.encoder.setVertexBuffer(0, entry.vertexBuffer);
            context.encoder.setIndexBuffer(entry.indexBuffer, 0, entry.indexCount);
            context.encoder.submit(context.viewId, program_);
            ++stats_.drawCalls;
        }
    }

    hbg::render::ForwardRenderer* renderer_ = nullptr;
    hbg::gfx::ResourceManager* resources_ = nullptr;
    std::unordered_map<std::uint64_t, Entry> entries_;
    hbg::gfx::VertexLayout layout_;
    hbg::gfx::ProgramHandle program_;
    bgfx::UniformHandle viewProjection_{BGFX_INVALID_HANDLE};
    DynamicMeshStats stats_;
};

#endif

} // namespace

bool validateDynamicMeshDesc(const DynamicMeshDesc& desc, std::string* error) {
    if (validateIndices(desc, error, true)) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    return false;
}

DynamicMeshSink* dynamicMeshSink(RenderDevice& device) noexcept { return device.dynamicMeshSink(); }

std::unique_ptr<DynamicMeshSink> makeDynamicMeshSink(RenderDevice& device, std::string* error) {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    if (!device.initialized()) {
        fail(error, "dynamic mesh sink requires an initialized render device");
        return nullptr;
    }
    auto* renderer = device.forwardRenderer();
    auto* resources = device.resources();
    if (renderer == nullptr || resources == nullptr) {
        fail(error, "dynamic mesh sink requires a GPU renderer");
        return nullptr;
    }
    auto sink = std::make_unique<HbgDynamicMeshSink>(*renderer, *resources);
    if (!sink->initialize(error)) {
        return nullptr;
    }
    return sink;
#else
    (void)device;
    fail(error, "dynamic mesh sink requires a GPU renderer");
    return nullptr;
#endif
}

} // namespace hbn::render

#define HBN_TERRAIN_SPLAT_SINK_EMBED
#include "terrain_splat_sink.cpp"
#undef HBN_TERRAIN_SPLAT_SINK_EMBED