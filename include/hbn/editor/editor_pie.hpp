#pragma once

#include <memory>
#include <string>

namespace hbn {
class World;
}

namespace hbn::editor {

class EditorPieSession {
  public:
    EditorPieSession();
    ~EditorPieSession();

    EditorPieSession(const EditorPieSession&) = delete;
    EditorPieSession& operator=(const EditorPieSession&) = delete;

    bool start(const hbn::World& editWorld, std::string* error = nullptr);
    void stop();

    bool active() const noexcept;
    hbn::World* playWorld() noexcept;
    const hbn::World* playWorld() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::editor
