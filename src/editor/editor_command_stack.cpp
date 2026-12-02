#include <hbn/editor/editor_command_stack.hpp>

#include <utility>

namespace hbn::editor {

EditorCommandStack::EditorCommandStack(const std::size_t limit) : limit_(limit) {}

void EditorCommandStack::push(EditorCommand command) {
    if (limit_ == 0 || !command.undo || !command.redo) {
        return;
    }
    redo_.clear();
    undo_.push_back(std::move(command));
    while (undo_.size() > limit_) {
        undo_.erase(undo_.begin());
    }
}

bool EditorCommandStack::undo() {
    if (undo_.empty()) {
        return false;
    }
    EditorCommand command = std::move(undo_.back());
    undo_.pop_back();
    command.undo();
    redo_.push_back(std::move(command));
    return true;
}

bool EditorCommandStack::redo() {
    if (redo_.empty()) {
        return false;
    }
    EditorCommand command = std::move(redo_.back());
    redo_.pop_back();
    command.redo();
    undo_.push_back(std::move(command));
    return true;
}

void EditorCommandStack::clear() {
    undo_.clear();
    redo_.clear();
}

bool EditorCommandStack::canUndo() const noexcept { return !undo_.empty(); }

bool EditorCommandStack::canRedo() const noexcept { return !redo_.empty(); }

std::size_t EditorCommandStack::undoSize() const noexcept { return undo_.size(); }

std::size_t EditorCommandStack::redoSize() const noexcept { return redo_.size(); }

} // namespace hbn::editor
