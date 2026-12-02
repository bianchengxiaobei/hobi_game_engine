#pragma once

#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

#include <hbn/core/ids.hpp>

namespace hbn {
class World;
}

namespace hbn::editor {

struct EditorHierarchyItem {
    hbn::PersistentId id{};
    std::string name;
    int depth = 0;
    bool selected = false;
    bool hasChildren = false;
    bool expanded = true;
    bool disabled = false;
};

class EditorHierarchy {
  public:
    explicit EditorHierarchy(hbn::World& world);

    void setWorld(hbn::World& world);
    [[nodiscard]] std::vector<EditorHierarchyItem> items() const;
    [[nodiscard]] hbn::PersistentId selected() const noexcept;
    [[nodiscard]] const std::vector<hbn::PersistentId>& selection() const noexcept;
    [[nodiscard]] bool isSelected(hbn::PersistentId id) const noexcept;

    bool select(hbn::PersistentId id);
    bool toggleSelect(hbn::PersistentId id);
    void clearSelection();
    bool toggleExpanded(hbn::PersistentId id);
    [[nodiscard]] bool isExpanded(hbn::PersistentId id) const noexcept;
    void expandAll();
    void collapseAll();
    void setFilter(std::string filter);
    [[nodiscard]] const std::string& filter() const noexcept;

  private:
    hbn::World* world_ = nullptr;
    hbn::PersistentId selected_{};
    std::vector<hbn::PersistentId> selection_;
    std::unordered_set<hbn::PersistentId::Value> collapsed_;
    std::string filter_;
};

} // namespace hbn::editor
