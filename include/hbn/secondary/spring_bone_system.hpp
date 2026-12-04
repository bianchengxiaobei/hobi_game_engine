#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace hbn {

class World;

namespace secondary {

struct SpringBoneStats {
    std::size_t chains = 0;
    std::size_t joints = 0;
    std::size_t colliders = 0;
    std::size_t solved = 0;
    std::size_t skippedStride = 0;
    std::size_t invalid = 0;
    double lastUpdateMs = 0.0;
    double maxUpdateMs = 0.0;
};

class SpringBoneSystem {
  public:
    SpringBoneSystem();
    ~SpringBoneSystem();

    SpringBoneSystem(const SpringBoneSystem&) = delete;
    SpringBoneSystem& operator=(const SpringBoneSystem&) = delete;
    SpringBoneSystem(SpringBoneSystem&&) = delete;
    SpringBoneSystem& operator=(SpringBoneSystem&&) = delete;

    bool update(World& world, float dt, std::string* error = nullptr);

    const SpringBoneStats& stats() const noexcept;
    const std::string& lastError() const noexcept;

    void reset() noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

std::uint64_t registerSpringBoneSystem(World& world, SpringBoneSystem& system, int priority = 20);

} // namespace secondary
} // namespace hbn
