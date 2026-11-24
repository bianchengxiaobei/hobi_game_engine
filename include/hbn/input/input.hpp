#pragma once

#include <cstdint>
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
    bool injectKey(char key, bool down);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn
