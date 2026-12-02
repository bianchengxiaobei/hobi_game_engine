#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>

namespace hbn {
class World;
}

namespace hbn::nav {

struct NavMeshBuildSettings {
    float agentRadius = 0.4f;
    float agentHeight = 1.8f;
    float maxClimb = 0.4f;
    float maxSlopeDegrees = 45.0f;
    float cellSize = 0.3f;
    float cellHeight = 0.2f;
    float maxEdgeLength = 12.0f;
    float maxSimplificationError = 1.3f;
    int minRegionArea = 64;
    int mergeRegionArea = 400;
};

struct NavMeshBuildResult {
    std::vector<std::byte> bytes;
    std::uint32_t polygonCount = 0;
    std::uint64_t sourceHash = 0;
};

bool buildNavMesh(std::span<const float> vertices, std::span<const std::int32_t> indices,
                  const NavMeshBuildSettings& settings, NavMeshBuildResult& out,
                  std::string* error = nullptr);

struct NavQueryFilter {
    std::uint32_t areaMask = 0xffffffffu;
    std::uint32_t excludeFlags = 0;
    float areaCosts[8] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
};

struct NavPath {
    std::vector<Vec3> points;
    bool complete = false;
};

enum class NavAgentStatus : std::uint8_t { Idle, Moving, PathPending, PathFailed, Inactive };

struct NavMeshStats {
    std::uint32_t tiles = 0;
    std::uint64_t bytes = 0;
    std::uint32_t polygons = 0;
    double lastQueryMs = 0.0;
    double maxQueryMs = 0.0;
};

class NavMeshService {
  public:
    NavMeshService();
    ~NavMeshService();

    NavMeshService(const NavMeshService&) = delete;
    NavMeshService& operator=(const NavMeshService&) = delete;
    NavMeshService(NavMeshService&&) = delete;
    NavMeshService& operator=(NavMeshService&&) = delete;

    bool load(std::span<const std::byte> bytes, std::string* error = nullptr);
    void unload();

    bool ready() const noexcept;

    bool samplePosition(Vec3 position, float maxDistance, Vec3& out) const;
    bool projectToNavMesh(Vec3 position, float maxDistance, Vec3& out) const;
    bool raycast(Vec3 from, Vec3 to, Vec3& hit) const;
    bool findPath(Vec3 from, Vec3 to, const NavQueryFilter& filter, NavPath& out,
                  std::string* error = nullptr) const;

    bool debugLines(std::vector<Vec3>& lines) const;
    const NavMeshStats& stats() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

struct NavAgentRuntimeState {
    Vec3 destination{};
    Vec3 desiredVelocity{};
    NavAgentStatus status = NavAgentStatus::Idle;
    std::size_t pathIndex = 0;
    NavPath path;
    bool destinationSet = false;
    bool fromComponent = false;
};

class NavAgentSystem {
  public:
    explicit NavAgentSystem(NavMeshService& navMesh);
    ~NavAgentSystem();

    NavAgentSystem(const NavAgentSystem&) = delete;
    NavAgentSystem& operator=(const NavAgentSystem&) = delete;
    NavAgentSystem(NavAgentSystem&&) = delete;
    NavAgentSystem& operator=(NavAgentSystem&&) = delete;

    void setDestination(PersistentId agent, Vec3 destination);
    void clearDestination(PersistentId agent);
    bool state(PersistentId agent, NavAgentRuntimeState& out) const;
    void update(World& world, float deltaSeconds);
    void reset();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::nav
