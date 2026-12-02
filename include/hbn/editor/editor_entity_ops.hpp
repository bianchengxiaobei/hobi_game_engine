#pragma once

#include <hbn/core/ids.hpp>

#include <string>
#include <string_view>

namespace hbn {
class World;
}

namespace hbn::editor {

class EditorEntityOps {
  public:
    explicit EditorEntityOps(hbn::World& world);

    void setWorld(hbn::World& world);
    hbn::PersistentId addEntity(hbn::PersistentId parent, std::string_view name);
    hbn::PersistentId duplicate(hbn::PersistentId id, std::string* error = nullptr);
    bool setEnabled(hbn::PersistentId id, bool enabled, std::string* error = nullptr);
    bool reparent(hbn::PersistentId id, hbn::PersistentId newParent, std::string* error = nullptr);
    bool moveSibling(hbn::PersistentId id, int delta, std::string* error = nullptr);
    bool destroy(hbn::PersistentId id, std::string* error = nullptr);

  private:
    hbn::World* world_ = nullptr;
};

} // namespace hbn::editor
