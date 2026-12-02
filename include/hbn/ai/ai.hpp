#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/core/math.hpp>
#include <hbn/scene/ai_components.hpp>

namespace hbn {
class World;
}

namespace hbn::ai {

enum class BehaviorTreeStatus : std::uint8_t { Idle, Running, Success, Failure, FailedToLoad };

struct BehaviorTreeStats {
    std::uint32_t instances = 0;
    std::uint64_t ticks = 0;
    std::uint32_t loadFailures = 0;
    std::uint32_t tickFailures = 0;
    double lastTickMs = 0.0;
    double maxTickMs = 0.0;
};

struct BehaviorTreeDebugNode {
    std::string name;
    std::string type;
    std::string status;
};
using ScriptNodeCallback = std::function<BehaviorTreeStatus(PersistentId, std::string_view)>;

enum class AiCommandKind : std::uint8_t { PlayAnimation, Signal, FaceTarget };

struct AiCommand {
    PersistentId entity{};
    AiCommandKind kind = AiCommandKind::Signal;
    std::string value;
    Vec3 direction{};
};

struct NavRequest {
    PersistentId entity{};
    Vec3 destination{};
    float speed = 3.5f;
    bool stop = false;
};

class BehaviorTreeService {
  public:
    BehaviorTreeService();
    ~BehaviorTreeService();

    BehaviorTreeService(const BehaviorTreeService&) = delete;
    BehaviorTreeService& operator=(const BehaviorTreeService&) = delete;
    BehaviorTreeService(BehaviorTreeService&&) = delete;
    BehaviorTreeService& operator=(BehaviorTreeService&&) = delete;

    bool initialize(World& world, asset::AssetService* assets = nullptr,
                    std::string* error = nullptr);
    void shutdown();

    bool loadTree(PersistentId entity, asset::AssetGuid asset, std::string* error = nullptr);
    bool loadTreeFromText(PersistentId entity, std::string_view text, std::string* error = nullptr);
    bool reloadTree(PersistentId entity, std::string* error = nullptr);
    bool haltTree(PersistentId entity);
    bool restartTree(PersistentId entity);

    bool setBlackboard(PersistentId entity, std::string_view key, const BlackboardValue& value);
    bool getBlackboard(PersistentId entity, std::string_view key, BlackboardValue& out) const;

    void setScriptNodeCallback(ScriptNodeCallback callback);

    void update(World& world, float deltaSeconds);
    BehaviorTreeStatus status(PersistentId entity) const;
    const BehaviorTreeStats& stats() const noexcept;

    bool debugSnapshot(PersistentId entity, std::vector<BehaviorTreeDebugNode>& out) const;

    std::span<const NavRequest> navRequests() const noexcept;
    std::span<const AiCommand> commands() const noexcept;
    void clearOutputs() noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

void registerBehaviorTreeSystems(World& world, BehaviorTreeService& service);

} // namespace hbn::ai
