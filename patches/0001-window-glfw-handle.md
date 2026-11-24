# 0001 window: expose the GLFW handle

## Change

`renderer/src/app/window.h` declares `GLFWwindow* glfwWindow() const` and
`renderer/src/app/window.cpp` returns `m_window`.

## Reason

D003 keeps one GLFW window owned by `hbg::Window`. The future `hbn_input`/insys
backend needs the native GLFW handle to install callbacks without creating a
second window or reaching into private renderer state.

## Upstream state

The change is intentionally small and belongs in `ecs-graphics`. Rebase it onto
the pinned renderer commit when publishing the next renderer lock update.
