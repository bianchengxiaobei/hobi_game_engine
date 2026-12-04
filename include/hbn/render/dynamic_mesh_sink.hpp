#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include <hbn/asset/asset.hpp>
#include <hbn/core/math.hpp>

namespace hbn::render {

class RenderDevice;

struct DynamicMeshDesc {
    std::span<const Vec3> positions;
    std::span<const Vec3> normals;
    std::span<const Vec3> previousPositions;
    std::span<const std::uint32_t> indices;
    Bounds bounds;
    asset::AssetGuid material{};
    bool doubleSided = true;
    bool castShadows = true;
    bool receiveShadows = true;
};

struct DynamicMeshStats {
    std::uint32_t liveMeshes = 0;
    std::uint64_t created = 0;
    std::uint64_t updated = 0;
    std::uint64_t destroyed = 0;
    std::uint64_t drawCalls = 0;
    std::uint32_t lastVertexCount = 0;
    std::uint32_t lastIndexCount = 0;
};

bool validateDynamicMeshDesc(const DynamicMeshDesc& desc, std::string* error = nullptr);

// Main-thread, handle-based dynamic geometry submission. Positions are world
// space. create/update copy the spans before returning; callers may release the
// source buffers immediately. destroy releases the backing GPU buffers.
class DynamicMeshSink {
  public:
    virtual ~DynamicMeshSink() = default;

    DynamicMeshSink(const DynamicMeshSink&) = delete;
    DynamicMeshSink& operator=(const DynamicMeshSink&) = delete;

    virtual bool create(std::uint64_t handle, const DynamicMeshDesc& desc,
                        std::string* error = nullptr) = 0;
    virtual bool update(std::uint64_t handle, const DynamicMeshDesc& desc,
                        std::string* error = nullptr) = 0;
    virtual void destroy(std::uint64_t handle) = 0;
    virtual DynamicMeshStats stats() const noexcept { return {}; }

  protected:
    DynamicMeshSink() = default;
};

// Returns the backend sink owned by the device, or null when the device has no
// GPU renderer. The sink remains valid until RenderDevice::shutdown().
DynamicMeshSink* dynamicMeshSink(RenderDevice& device) noexcept;

// Creates an independent sink for the initialized device. Most callers should
// use dynamicMeshSink() so the device owns the lifetime.
std::unique_ptr<DynamicMeshSink> makeDynamicMeshSink(RenderDevice& device,
                                                     std::string* error = nullptr);

} // namespace hbn::render
