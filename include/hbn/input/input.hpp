#pragma once

#include <cstdint>
#include <hbn/input/ui_input_frame.hpp>
#include <memory>
#include <string>

namespace hbn {

struct InputVector2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct InputSnapshot {
    bool available = false;
    InputVector2 move;
    bool jumpPressed = false;
    bool jumpHeld = false;
    bool jumpReleased = false;
    bool firePressed = false;
    bool fireHeld = false;
    bool fireReleased = false;
    std::uint64_t frame = 0;
};

struct InputService {
  public:
    InputService();
    ~InputService();

    InputService(const InputService&) = delete;
    InputService& operator=(const InputService&) = delete;
    InputService(InputService&&) = delete;
    InputService& operator=(InputService&&) = delete;

    bool initialize(void* nativeWindow, std::string* error = nullptr);
    void shutdown();
    bool initialized() const noexcept;
    void update(double deltaTime);
    InputSnapshot snapshot() const;
    InputUiFrame uiFrame();
    bool injectKey(char key, bool down);

    /// Applies the current UI capture state to subsequent snapshots.
    void setUiCapture(bool pointer, bool keyboard, bool text);
    bool uiCapturesPointer() const noexcept;
    bool uiCapturesKeyboard() const noexcept;
    bool uiCapturesText() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn
