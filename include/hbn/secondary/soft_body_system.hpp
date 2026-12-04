#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <hbn/core/math.hpp>
#include <hbn/secondary/cloth_asset.hpp>
#include <hbn/secondary/soft_body.hpp>

namespace hbn {

class World;

namespace physics {
class PhysicsWorld;
}

namespace secondary {

struct SoftBodySource {
    ClothAsset cloth;
    std::vector<Vec3> vertices;
    std::vector<std::uint32_t> indices;
};

using SoftBodySourceProvider =
    std::function<bool(const asset::AssetGuid&, SoftBodySource&, std::string*)>;

struct SoftBodyStats {
    std::size_t instances = 0;
    std::size_t active = 0;
    std::size_t skinned = 0;
    std::size_t invalid = 0;
    std::size_t skipped = 0;
    double lastUpdateMs = 0.0;
    double maxUpdateMs = 0.0;
};

class SoftBodySystem {
  public:
    SoftBodySystem();
    ~SoftBodySystem();

    SoftBodySystem(const SoftBodySystem&) = delete;
    SoftBodySystem& operator=(const SoftBodySystem&) = delete;
    SoftBodySystem(SoftBodySystem&&) = delete;
    SoftBodySystem& operator=(SoftBodySystem&&) = delete;

    void setPhysics(physics::PhysicsWorld* physics) noexcept;
    void setSourceProvider(SoftBodySourceProvider provider);

    bool update(World& world, float dt, std::string* error = nullptr);

    const SoftBodyStats& stats() const noexcept;
    const std::string& lastError() const noexcept;

    void reset() noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

std::uint64_t registerSoftBodySystem(World& world, SoftBodySystem& system, int priority = 10);

} // namespace secondary
} // namespace hbn
