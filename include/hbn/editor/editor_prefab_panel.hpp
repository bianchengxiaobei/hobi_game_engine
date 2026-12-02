#pragma once

#include <hbn/core/ids.hpp>
#include <hbn/scene/prefab.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn {
class World;
}

namespace hbn::editor {

struct EditorPrefabRefreshStats {
    std::size_t nested = 0;
    std::size_t entities = 0;
    std::size_t components = 0;
};

class EditorPrefabPanel {
  public:
    bool createFromSelection(const hbn::World& world, hbn::PersistentId root,
                             std::string* error = nullptr);
    bool instantiate(hbn::World& world, hbn::PersistentId parent,
                     const hbn::LocalTransform& rootTransform, std::string* error = nullptr,
                     hbn::PersistentId* outRoot = nullptr);

    bool save(std::string_view path, std::string* error = nullptr) const;
    bool load(std::string_view path, std::string* error = nullptr);
    bool capture(std::vector<std::byte>& out, std::string* error = nullptr) const;
    bool restore(std::span<const std::byte> bytes, std::string* error = nullptr);

    bool applyInstanceOverrides(hbn::World& world, hbn::PersistentId instanceRoot,
                                hbn::scene::PrefabOverrideStats* stats = nullptr,
                                std::string* error = nullptr);
    bool revertInstanceOverrides(hbn::World& world, hbn::PersistentId instanceRoot,
                                 hbn::scene::PrefabOverrideStats* stats = nullptr,
                                 std::string* error = nullptr) const;
    bool rebuildInstance(hbn::World& world, hbn::PersistentId instanceRoot,
                         hbn::PersistentId* outRoot = nullptr,
                         hbn::scene::PrefabInstanceStats* stats = nullptr,
                         std::string* error = nullptr) const;
    bool refreshNested(hbn::World& world, hbn::PersistentId root, std::string_view assetsRoot,
                       EditorPrefabRefreshStats* stats = nullptr, std::string* error = nullptr);

    bool beginEdit(std::string* error = nullptr);
    void endEdit() noexcept;
    [[nodiscard]] bool editing() const noexcept;
    [[nodiscard]] hbn::World* editWorld() noexcept;
    [[nodiscard]] const hbn::World* editWorld() const noexcept;
    [[nodiscard]] hbn::PersistentId editRoot() const noexcept;

    void clear();
    [[nodiscard]] bool hasPrefab() const noexcept;
    [[nodiscard]] std::size_t entityCount() const noexcept;

  private:
    hbn::scene::Prefab prefab_;
    bool editing_ = false;
};

} // namespace hbn::editor
