#pragma once

#include <cstddef>
#include <functional>
#include <vector>

namespace hbn::editor {

struct EditorCommand {
    std::function<void()> undo;
    std::function<void()> redo;
};

class EditorCommandStack {
  public:
    explicit EditorCommandStack(std::size_t limit = 200);

    void push(EditorCommand command);
    bool undo();
    bool redo();
    void clear();

    bool canUndo() const noexcept;
    bool canRedo() const noexcept;
    std::size_t undoSize() const noexcept;
    std::size_t redoSize() const noexcept;

  private:
    std::size_t limit_ = 200;
    std::vector<EditorCommand> undo_;
    std::vector<EditorCommand> redo_;
};

} // namespace hbn::editor
