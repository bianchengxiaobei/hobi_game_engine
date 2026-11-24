#pragma once

#include <string>

namespace hbn::platform {

struct WindowDesc {
    int width = 1280;
    int height = 720;
    std::string title = "hobi_new";
    bool resizable = true;
    bool visible = true;
};

class IWindow {
  public:
    virtual ~IWindow() = default;

    virtual bool initialize(const WindowDesc& desc, std::string* error = nullptr) = 0;
    virtual void shutdown() = 0;

    virtual bool pollEvents() = 0;
    virtual void waitEvents(double seconds) = 0;
    virtual bool shouldClose() const = 0;
    virtual void requestClose() = 0;
    virtual void minimize() = 0;
    virtual void restore() = 0;
    virtual void resize(int width, int height) = 0;

    virtual void* nativeHandle() const = 0;
    virtual void* inputHandle() const = 0;
    virtual int width() const = 0;
    virtual int height() const = 0;
    virtual float dpiScale() const = 0;
    virtual bool minimized() const = 0;
    virtual bool takeResized() = 0;
};

} // namespace hbn::platform
