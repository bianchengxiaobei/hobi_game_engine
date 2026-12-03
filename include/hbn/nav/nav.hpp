#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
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
    int tileX = 0;
    int tileY = 0;
    unsigned tileLayer = 0;
    float gridOriginX = 0.0f;
    float gridOriginZ = 0.0f;
    float gridTileWidth = 0.0f;
    float gridTileHeight = 0.0f;
};

struct NavMeshBuildResult {
    std::vector<std::byte> bytes;
    std::uint32_t polygonCount = 0;
    std::uint64_t sourceHash = 0;
    std::int32_t tileX = 0;
    std::int32_t tileY = 0;
    std::uint32_t tileLayer = 0;
};

enum class NavTraversalKind : std::uint8_t { Jump, Door };

inline constexpr unsigned short kNavOffMeshDoorFlag = 0x0002;
inline constexpr std::uint8_t kNavPathOffMeshFlag = 0x04;
inline constexpr std::uint8_t kNavPathDoorFlag = 0x08;

struct NavOffMeshLink {
    Vec3 start{};
    Vec3 end{};
    float radius = 0.5f;
    unsigned short flags = 0x01;
    unsigned char area = 0;
    bool bidirectional = true;
    unsigned int userId = 0;
    NavTraversalKind traversal = NavTraversalKind::Jump;
};

struct NavTraversalEvent {
    PersistentId entity{};
    NavTraversalKind kind = NavTraversalKind::Jump;
    Vec3 from{};
    Vec3 to{};
};

using NavBakeProgressCallback = std::function<bool(float progress)>;

bool buildNavMeshTiles(std::span<const float> vertices, std::span<const std::int32_t> indices,
                       const NavMeshBuildSettings& settings, std::vector<NavMeshBuildResult>& out,
                       std::string* error = nullptr,
                       std::span<const NavOffMeshLink> offMeshLinks = {},
                       NavBakeProgressCallback progress = {});

bool buildNavMesh(std::span<const float> vertices, std::span<const std::int32_t> indices,
                  const NavMeshBuildSettings& settings, NavMeshBuildResult& out,
                  std::string* error = nullptr, std::span<const NavOffMeshLink> offMeshLinks = {},
                  NavBakeProgressCallback progress = {});

struct NavQueryFilter {
    std::uint32_t areaMask = 0xffffffffu;
    std::uint32_t excludeFlags = 0;
    float areaCosts[8] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
};

struct NavPath {
    std::vector<Vec3> points;
    std::vector<std::uint8_t> flags;
    bool complete = false;
};

using NavTraversalCallback = std::function<void(PersistentId, NavTraversalKind, Vec3, Vec3)>;

enum class NavAgentStatus : std::uint8_t { Idle, Moving, PathPending, PathFailed, Inactive };
enum class NavTileState : std::uint8_t { Loaded, Missing, OutOfBounds };

struct NavTileInfo {
    int tileX = 0;
    int tileY = 0;
    unsigned tileLayer = 0;
    Vec3 min{};
    Vec3 max{};
    std::uint32_t polygons = 0;
    std::uint64_t bytes = 0;
};

struct NavMeshStats {
    std::uint32_t tiles = 0;
    std::uint64_t bytes = 0;
    std::uint32_t polygons = 0;
    double lastQueryMs = 0.0;
    double maxQueryMs = 0.0;
    std::uint64_t budgetBytes = 0;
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
    bool addTile(std::span<const std::byte> bytes, std::string* error = nullptr);
    bool removeTile(int tileX, int tileY, unsigned tileLayer = 0);
    void unload();

    void setTileBudget(std::uint64_t bytes) noexcept;
    std::uint32_t trimTiles(Vec3 focus, std::uint32_t maxRemovals = 64);
    void setTilePinned(int tileX, int tileY, unsigned tileLayer, bool pinned);
    bool tilePinned(int tileX, int tileY, unsigned tileLayer) const noexcept;

    bool ready() const noexcept;

    bool samplePosition(Vec3 position, float maxDistance, Vec3& out) const;
    bool projectToNavMesh(Vec3 position, float maxDistance, Vec3& out) const;
    bool raycast(Vec3 from, Vec3 to, Vec3& hit) const;
    bool findPath(Vec3 from, Vec3 to, const NavQueryFilter& filter, NavPath& out,
                  std::string* error = nullptr) const;
    bool nearestPoly(Vec3 position, float maxDistance, std::uint64_t& reference) const;
    bool nearestPoly(Vec3 position, float maxDistance, const NavQueryFilter& filter,
                     std::uint64_t& reference) const;
    NavTileState tileState(Vec3 position) const;
    // Internal integration hooks for NavAgentSystem; do not retain across frames.
    void* nativeNavMesh() const noexcept;
    std::uint64_t revision() const noexcept;

    bool debugLines(std::vector<Vec3>& lines) const;
    std::vector<NavTileInfo> tiles() const;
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

struct NavAgentSystemStats {
    std::uint32_t pathBudget = 4;
    std::uint32_t pathQueries = 0;
    std::uint32_t pendingPathRequests = 0;
    std::uint32_t crowdAgents = 0;
    double lastUpdateMs = 0.0;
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
    void cancelPath(PersistentId agent);
    void setPathBudget(std::uint32_t maxPathsPerFrame) noexcept;
    void setAreaCost(std::uint32_t area, float cost) noexcept;
    void setAgentPriority(PersistentId agent, int priority);
    void setAgentSeparationWeight(PersistentId agent, float weight);
    void setDirectMovement(bool enabled) noexcept;
    void setTraversalCallback(NavTraversalCallback callback);
    bool state(PersistentId agent, NavAgentRuntimeState& out) const;
    const NavAgentSystemStats& stats() const noexcept;
    void update(World& world, float deltaSeconds);
    void reset();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::nav
