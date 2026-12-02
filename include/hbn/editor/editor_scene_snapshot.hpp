#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace hbn {
class World;
}

namespace hbn::editor {

class EditorSceneSnapshot {
  public:
    static bool capture(const hbn::World& world, std::vector<std::byte>& bytes,
                        std::string* error = nullptr);
    static bool restore(std::span<const std::byte> bytes, hbn::World& world,
                        std::string* error = nullptr);
};

} // namespace hbn::editor