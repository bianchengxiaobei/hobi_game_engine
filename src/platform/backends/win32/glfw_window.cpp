#include "glfw_window.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#if defined(_WIN32)
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif

#include <string>

namespace hbn::platform {

GlfwWindow::~GlfwWindow() { shutdown(); }

bool GlfwWindow::initialize(const WindowDesc& desc, std::string* error) {
    if (window_ != nullptr) {
        if (error != nullptr) {
            *error = "window is already initialized";
        }
        return false;
    }
    if (!glfwInit()) {
        if (error != nullptr) {
            *error = "glfwInit failed";
        }
        return false;
    }

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, desc.resizable ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHint(GLFW_VISIBLE, desc.visible ? GLFW_TRUE : GLFW_FALSE);

    window_ = glfwCreateWindow(desc.width, desc.height, desc.title.c_str(), nullptr, nullptr);
    if (window_ == nullptr) {
        glfwTerminate();
        if (error != nullptr) {
            *error = "glfwCreateWindow failed";
        }
        return false;
    }

    glfwSetWindowUserPointer(window_, this);
    glfwSetFramebufferSizeCallback(window_, framebufferSizeCallback);
    glfwGetFramebufferSize(window_, &width_, &height_);

    float scaleX = 1.0f;
    float scaleY = 1.0f;
    glfwGetWindowContentScale(window_, &scaleX, &scaleY);
    dpiScale_ = scaleX;
    resized_ = false;
    return true;
}

void GlfwWindow::shutdown() {
    if (window_ != nullptr) {
        glfwDestroyWindow(window_);
        window_ = nullptr;
        glfwTerminate();
    }
    width_ = 0;
    height_ = 0;
    dpiScale_ = 1.0f;
    resized_ = false;
}

bool GlfwWindow::pollEvents() {
    if (window_ == nullptr) {
        return false;
    }
    glfwPollEvents();
    return glfwWindowShouldClose(window_) == GLFW_FALSE;
}

void GlfwWindow::waitEvents(double seconds) {
    if (window_ == nullptr) {
        return;
    }
    if (seconds <= 0.0) {
        glfwWaitEvents();
    } else {
        glfwWaitEventsTimeout(seconds);
    }
}

bool GlfwWindow::shouldClose() const {
    return window_ == nullptr || glfwWindowShouldClose(window_) != GLFW_FALSE;
}

void GlfwWindow::requestClose() {
    if (window_ != nullptr) {
        glfwSetWindowShouldClose(window_, GLFW_TRUE);
    }
}

void* GlfwWindow::nativeHandle() const {
#if defined(_WIN32)
    return window_ != nullptr ? reinterpret_cast<void*>(glfwGetWin32Window(window_)) : nullptr;
#else
    return nullptr;
#endif
}

int GlfwWindow::width() const { return width_; }

int GlfwWindow::height() const { return height_; }

float GlfwWindow::dpiScale() const { return dpiScale_; }

bool GlfwWindow::takeResized() {
    const bool resized = resized_;
    resized_ = false;
    return resized;
}

GLFWwindow* GlfwWindow::glfwWindow() const noexcept { return window_; }

void GlfwWindow::framebufferSizeCallback(GLFWwindow* window, int width, int height) {
    auto* self = static_cast<GlfwWindow*>(glfwGetWindowUserPointer(window));
    if (self == nullptr) {
        return;
    }
    self->width_ = width;
    self->height_ = height;
    self->resized_ = true;
}

} // namespace hbn::platform
