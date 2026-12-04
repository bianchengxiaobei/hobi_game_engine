#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>

namespace hbn {

class World;
struct Destructible;

} // namespace hbn

namespace hbn::destruction {

inline constexpr std::uint32_t kApiVersion = 1;

struct ModuleInfo {
    std::uint32_t apiVersion = kApiVersion;
};

struct Capabilities {
    bool fractureProvider = false;
    bool characterRagdoll = false;
    bool runtimeVoronoi = false;
};

struct DamageEvent {
    PersistentId target{};
    float amount = 0.0F;
    Vec3 point{};
    Vec3 normal{};
    float impulse = 0.0F;
    PersistentId source{};
};

struct FractureRequest {
    asset::AssetGuid mesh{};
    Mat4 world = Mat4::identity();
    Vec3 impactPoint{};
    Vec3 impactNormal{};
    float energy = 0.0F;
    std::uint32_t seed = 0;
};

struct FractureChunkDesc {
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<Vec2> uvs;
    std::vector<std::uint32_t> indices;
    std::vector<Vec3> convexHull;
    Mat4 localTransform = Mat4::identity();
    float mass = 1.0F;
    asset::AssetGuid material{};
    asset::AssetGuid meshAsset{};
};

struct DebrisTag {
    PersistentId owner{};
    std::uint64_t spawnedFrame = 0;
    float lifetime = 5.0F;
    float age = 0.0F;
};

struct DebrisChunk {
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<Vec2> uvs;
    std::vector<std::uint32_t> indices;
    std::vector<Vec3> convexHull;
    float mass = 1.0F;
    asset::AssetGuid material{};
};

struct FractureMeshUpdate {
    std::uint64_t handle = 0;
    std::span<const Vec3> positions;
    std::span<const Vec3> normals;
    std::span<const std::uint32_t> indices;
    Bounds bounds;
    asset::AssetGuid material{};
    bool doubleSided = true;
    bool castShadows = true;
};

using FractureMeshSink = std::function<bool(const FractureMeshUpdate&, std::string*)>;

class FractureProvider {
  public:
    virtual ~FractureProvider() = default;

    virtual bool fracture(const FractureRequest& request, std::vector<FractureChunkDesc>& chunks,
                          std::string* error = nullptr) = 0;
};

struct DestructionSystemConfig {
    std::uint32_t maxChunksPerObject = 32;
    std::uint32_t globalChunkBudget = 64;
    std::uint32_t hardChunkBudget = 128;
    std::uint32_t maxChunksPerFrame = 16;
};

struct DestructionSystemStats {
    std::size_t activeDebris = 0;
    std::size_t pendingChunks = 0;
    std::size_t pendingDamage = 0;
    std::size_t spawnedDebris = 0;
    std::size_t activatedRagdolls = 0;
    std::size_t detachedParts = 0;
    std::size_t destroyedObjects = 0;
    std::size_t failedFractures = 0;
    std::size_t failedCharacters = 0;
    std::size_t skippedChunks = 0;
    std::size_t skippedParts = 0;
    std::string lastError;
};

class DestructionSystem {
  public:
    DestructionSystem() = default;
    explicit DestructionSystem(FractureProvider* provider,
                               DestructionSystemConfig config = DestructionSystemConfig{});

    DestructionSystem(const DestructionSystem&) = delete;
    DestructionSystem& operator=(const DestructionSystem&) = delete;
    DestructionSystem(DestructionSystem&&) = delete;
    DestructionSystem& operator=(DestructionSystem&&) = delete;

    void setProvider(FractureProvider* provider) noexcept;
    [[nodiscard]] FractureProvider* provider() const noexcept;
    [[nodiscard]] const DestructionSystemConfig& config() const noexcept;

    // Queues one damage event. Events are merged and resolved by update().
    void applyDamage(const DamageEvent& event);

    // Applies queued damage, calls the provider, and queues debris entities and
    // the intact-object hide through the World CommandBuffer. Structural changes
    // become visible at EndFrame flush.
    bool update(World& world, float dt, std::string* error = nullptr);

    [[nodiscard]] const DestructionSystemStats& stats() const noexcept;
    [[nodiscard]] std::uint64_t frame() const noexcept;

    // Clears pending work. Already-created debris and DestructibleState remain.
    void reset() noexcept;

  private:
    struct PendingFracture {
        PersistentId owner{};
        Mat4 ownerWorld = Mat4::identity();
        Vec3 impactPoint{};
        Vec3 impactNormal{};
        float impulse = 0.0F;
        std::vector<FractureChunkDesc> chunks;
        std::size_t next = 0;
        float lifetime = 5.0F;
    };

    std::size_t pumpPending(World& world, std::size_t activeDebris, std::size_t spawnedThisUpdate);
    bool destroyCharacter(World& world, PersistentId owner, const Destructible& destructible,
                          const DamageEvent& event, std::string* error);

    FractureProvider* provider_ = nullptr;
    DestructionSystemConfig config_{};
    std::vector<DamageEvent> pendingDamage_;
    std::vector<PendingFracture> pendingFractures_;
    DestructionSystemStats stats_{};
    std::uint64_t frame_ = 0;
    std::uint32_t seed_ = 0;
};

std::uint64_t registerDestructionSystem(World& world, DestructionSystem& system, int priority = 30);

ModuleInfo moduleInfo() noexcept;
Capabilities capabilities() noexcept;

} // namespace hbn::destruction
