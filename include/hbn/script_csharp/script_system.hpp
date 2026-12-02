#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include <entt/entity/entity.hpp>

#include <hbn/script_csharp/script_component.hpp>
#include <hbn/script_csharp/script_service.hpp>

namespace hbn {
class World;
}

namespace hbn::script {

struct ScriptSystemHandles {
    std::uint64_t update = 0;
    std::uint64_t lateUpdate = 0;
};

struct ScriptSystemBinding {
    int handle = -1;
    std::string className;
};

class ScriptUpdateSystem {
  public:
    explicit ScriptUpdateSystem(ScriptService& service);
    ~ScriptUpdateSystem();

    ScriptUpdateSystem(const ScriptUpdateSystem&) = delete;
    ScriptUpdateSystem& operator=(const ScriptUpdateSystem&) = delete;
    ScriptUpdateSystem(ScriptUpdateSystem&&) = delete;
    ScriptUpdateSystem& operator=(ScriptUpdateSystem&&) = delete;

    bool update(World& world, float deltaSeconds, std::uint64_t frame, bool late = false,
                std::string* error = nullptr);

    [[nodiscard]] std::size_t activeCount() const noexcept;
    [[nodiscard]] int instanceHandle(entt::entity entity) const noexcept;
    [[nodiscard]] const std::string& lastError() const noexcept;

  private:
    ScriptService* service_ = nullptr;
    std::unordered_map<std::uint32_t, ScriptSystemBinding> instances_;
    std::unordered_set<std::uint32_t> failed_;
    std::uint64_t revision_ = 0;
    std::string lastError_;
};

ScriptSystemHandles attachScriptSystems(hbn::World& world, ScriptUpdateSystem& system,
                                        int priority = 0);
void detachScriptSystems(hbn::World& world, ScriptSystemHandles handles) noexcept;

} // namespace hbn::script
