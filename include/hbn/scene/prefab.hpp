#pragma once

#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_loader.hpp>

namespace hbn {

class World;
class CommandBuffer;

namespace scene {

struct PrefabInstanceStats {
    std::size_t entities = 0;
    std::size_t components = 0;
};

struct PrefabOverrideStats {
    std::size_t entities = 0;
    std::size_t components = 0;
    std::size_t addedComponents = 0;
    std::size_t removedComponents = 0;
    std::size_t addedEntities = 0;
    std::size_t removedEntities = 0;
    std::size_t nestedEntities = 0;
    std::size_t nestedComponents = 0;
    std::size_t skipped = 0;
};

class Prefab {
  public:
    Prefab();
    ~Prefab();

    Prefab(const Prefab&) = delete;
    Prefab& operator=(const Prefab&) = delete;
    Prefab(Prefab&&) noexcept;
    Prefab& operator=(Prefab&&) noexcept;

    static bool create(const SceneData& scene, PersistentId root, asset::AssetGuid guid,
                       Prefab& out, std::string* error = nullptr);
    static bool decode(std::span<const std::byte> data, Prefab& out, std::string* error = nullptr);
    bool encode(std::vector<std::byte>& out, std::string* error = nullptr) const;

    bool instantiate(World& target, PersistentId parent, const LocalTransform& rootTransform,
                     std::string* error = nullptr, PrefabInstanceStats* stats = nullptr,
                     PersistentId* outRoot = nullptr) const;

    bool instantiateDeferred(World& target, CommandBuffer& commands, PersistentId parent,
                             const LocalTransform& rootTransform, std::string* error = nullptr,
                             PrefabInstanceStats* stats = nullptr,
                             PersistentId* outRoot = nullptr) const;

    // Copies component values/presence, appends instance-only child entities, and
    // removes template entities absent from the instance. Revert keeps the instance
    // root LocalTransform so placement is preserved.
    bool applyInstanceOverrides(World& target, PersistentId instanceRoot,
                                PrefabOverrideStats* stats = nullptr, std::string* error = nullptr);
    bool revertInstanceOverrides(World& target, PersistentId instanceRoot,
                                 PrefabOverrideStats* stats = nullptr,
                                 std::string* error = nullptr) const;
    bool rebuildInstance(World& target, PersistentId instanceRoot, PersistentId* outRoot = nullptr,
                         PrefabInstanceStats* stats = nullptr, std::string* error = nullptr) const;

    bool valid() const noexcept;
    // Mutable access is intended for editor prefab-edit sessions; structural edits
    // must still use the world CommandBuffer.
    hbn::World* world() noexcept;
    const hbn::World* world() const noexcept;
    std::size_t entityCount() const noexcept;
    PersistentId rootSourceId() const noexcept;
    asset::AssetGuid sourceGuid() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace scene
} // namespace hbn
