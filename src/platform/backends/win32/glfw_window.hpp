#pragma once

#include <hbn/platform/window.hpp>

struct GLFWwindow;

namespace hbn::platform {

class GlfwWindow final : public IWindow {
  public:
    ~GlfwWindow() override;

    bool initialize(const WindowDesc& desc, std::string* error = nullptr) override;
    void shutdown() override;

    bool pollEvents() override;
    void waitEvents(double seconds) override;
    bool shouldClose() const override;
    void requestClose() override;
    void minimize() override;
    void restore() override;
    void resize(int width, int height) override;

    void* nativeHandle() const override;
    void* inputHandle() const override;
    int width() const override;
    int height() const override;
    float dpiScale() const override;
    bool minimized() const override;
    bool takeResized() override;

    GLFWwindow* glfwWindow() const noexcept;

  private:
    static void framebufferSizeCallback(GLFWwindow* window, int width, int height);

    GLFWwindow* window_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    float dpiScale_ = 1.0f;
    bool resized_ = false;
};

} // namespace hbn::platform
