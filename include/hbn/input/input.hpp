#pragma once

#include <cstddef>
#include <cstdint>
#include <hbn/input/input_actions.hpp>
#include <hbn/input/ui_input_frame.hpp>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn {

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

struct InputBackendConfig {
    bool rawInput = true;
    bool xinput = true;
    bool hid = true;
};

struct InputConfig {
    std::string actionAssetPath;
    std::vector<std::uint8_t> actionAssetBytes;
    std::string bindingOverridesPath;

    std::uint32_t localPlayers = 1;
    InputBackendConfig backends;
    bool requireActionAsset = false;
    bool enableUiNavigation = true;
    bool enableInHeadless = false;
    std::string defaultActionMap = "Player";

    std::string assetSource;
};

struct InputActionHandle {
    std::uint32_t value = 0;

    constexpr explicit operator bool() const noexcept { return value != 0; }
    friend constexpr bool operator==(InputActionHandle left, InputActionHandle right) = default;
};

enum class InputKey : std::uint16_t {
    Unknown = 0,
    A,
    B,
    C,
    D,
    E,
    F,
    G,
    H,
    I,
    J,
    K,
    L,
    M,
    N,
    O,
    P,
    Q,
    R,
    S,
    T,
    U,
    V,
    W,
    X,
    Y,
    Z,
    Digit0,
    Digit1,
    Digit2,
    Digit3,
    Digit4,
    Digit5,
    Digit6,
    Digit7,
    Digit8,
    Digit9,
    F1,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
    Escape,
    Tab,
    CapsLock,
    LeftShift,
    RightShift,
    LeftCtrl,
    RightCtrl,
    LeftAlt,
    RightAlt,
    LeftSuper,
    RightSuper,
    Space,
    Enter,
    Backspace,
    Delete,
    Insert,
    Home,
    End,
    PageUp,
    PageDown,
    ArrowUp,
    ArrowDown,
    ArrowLeft,
    ArrowRight,
    Minus,
    Equal,
    LeftBracket,
    RightBracket,
    Backslash,
    Semicolon,
    Apostrophe,
    Comma,
    Period,
    Slash,
    Grave,
    Numpad0,
    Numpad1,
    Numpad2,
    Numpad3,
    Numpad4,
    Numpad5,
    Numpad6,
    Numpad7,
    Numpad8,
    Numpad9,
    NumpadAdd,
    NumpadSubtract,
    NumpadMultiply,
    NumpadDivide,
    NumpadDecimal,
    NumpadEnter,
    PrintScreen,
    ScrollLock,
    Pause,
    NumLock,
    Count,
};

enum class InputMouseButton : std::uint8_t { Left, Right, Middle, X1, X2 };
enum class InputGamepadButton : std::uint8_t {
    South,
    East,
    West,
    North,
    LeftBumper,
    RightBumper,
    Back,
    Start,
    LeftStick,
    RightStick,
    DPadUp,
    DPadDown,
    DPadLeft,
    DPadRight,
    Count,
};
enum class InputGamepadAxis : std::uint8_t {
    LeftX,
    LeftY,
    RightX,
    RightY,
    LeftTrigger,
    RightTrigger,
    Count,
};

inline constexpr std::size_t kInputMouseButtonCount = 5;
inline constexpr std::size_t kInputGamepadButtonCount = 14;
inline constexpr std::size_t kInputGamepadAxisCount = 6;

struct InputMouseState {
    bool available = false;
    InputVector2 position{};
    InputVector2 delta{};
    float wheelX = 0.0f;
    float wheelY = 0.0f;
    bool down[kInputMouseButtonCount]{};
    bool pressed[kInputMouseButtonCount]{};
    bool released[kInputMouseButtonCount]{};
};

struct InputKeyboardState {
    bool available = false;
};

struct InputGamepadState {
    bool available = false;
    float axes[kInputGamepadAxisCount]{};
    bool down[kInputGamepadButtonCount]{};
    bool pressed[kInputGamepadButtonCount]{};
    bool released[kInputGamepadButtonCount]{};
};

enum class InputActionEventType : std::uint8_t { Started, Performed, Canceled };

struct InputActionEvent {
    InputActionEventType type = InputActionEventType::Started;
    std::string action;
    std::uint32_t player = 0;
    float value = 0.0f;
    InputVector2 axis{};
    std::uint64_t frame = 0;
};

struct InputRebindRequest {
    std::uint32_t player = 0;
    std::string action;
    std::string bindingId;
    int bindingIndex = -1;
    std::string expectedControlLayout;
    float timeoutSeconds = 0.0f;
    bool excludePointer = true;
};

enum class InputRebindStatus : std::uint8_t { Idle, Waiting, Completed, Canceled, Failed };

struct InputRebindResult {
    InputRebindStatus status = InputRebindStatus::Idle;
    std::string action;
    std::string bindingId;
    std::string path;
    std::string error;
    std::vector<std::string> conflicts;
};

struct InputInjection {
    std::uint32_t player = 0;
    std::string action;
    bool hasButton = false;
    bool button = false;
    bool hasValue = false;
    float value = 0.0f;
    bool hasAxis = false;
    InputVector2 axis{};
};

struct InputTraceInfo {
    bool recording = false;
    std::uint64_t events = 0;
    std::uint64_t bytes = 0;
    std::uint64_t droppedEvents = 0;
    std::string error;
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
    bool initialize(const InputConfig& config, void* nativeWindow, std::string* error = nullptr);
    void shutdown();
    bool initialized() const noexcept;
    void update(double deltaTime);
    InputSnapshot snapshot() const;
    InputUiFrame uiFrame();
    bool injectKey(char key, bool down);

    /// Test/headless raw device injection; player selects that local player's device.
    /// Applied on the next update.
    bool injectMouseState(const InputMouseState& state);
    bool injectGamepadState(const InputGamepadState& state, std::uint32_t player = 0);

    InputActionHandle findAction(std::string_view actionName, std::uint32_t player = 0) const;
    InputActionState action(std::string_view actionName, std::uint32_t player = 0) const;
    InputActionState action(InputActionHandle handle) const;
    float axis1D(std::string_view actionName, std::uint32_t player = 0) const;
    InputVector2 axis2D(std::string_view actionName, std::uint32_t player = 0) const;
    bool button(std::string_view actionName, std::uint32_t player = 0) const;
    bool buttonPressed(std::string_view actionName, std::uint32_t player = 0) const;
    bool buttonReleased(std::string_view actionName, std::uint32_t player = 0) const;

    std::vector<InputActionInfo> actions() const;
    std::vector<InputBindingInfo> bindings(std::string_view actionName = {}) const;

    InputMouseState mouse(std::uint32_t player = 0) const;
    InputKeyboardState keyboard(std::uint32_t player = 0) const;
    InputGamepadState gamepad(std::uint32_t player = 0) const;
    bool keyDown(InputKey key) const;
    bool keyPressed(InputKey key) const;
    bool keyReleased(InputKey key) const;
    bool gamepadButtonDown(InputGamepadButton button, std::uint32_t player = 0) const;
    float gamepadAxis(InputGamepadAxis axis, std::uint32_t player = 0) const;

    std::span<const InputActionEvent> events() const;

    bool setActionMapEnabled(std::string_view mapName, bool enabled, std::uint32_t player = 0);
    bool switchActionMap(std::string_view mapName, std::uint32_t player = 0);
    std::string currentActionMap(std::uint32_t player = 0) const;
    bool setControlScheme(std::string_view schemeName, std::uint32_t player = 0);
    std::uint32_t localPlayerCount() const;

    bool startRebind(const InputRebindRequest& request, std::string* error = nullptr);
    InputRebindResult pollRebind();
    void cancelRebind();
    bool resetBinding(std::string_view action, std::string_view bindingId,
                      std::string* error = nullptr);
    bool resetAllBindings(std::string* error = nullptr);
    bool saveBindingOverrides(std::string* error = nullptr);
    bool loadBindingOverrides(std::string* error = nullptr);

    void queueInjection(const InputInjection& injection);
    void queueInjection(std::span<const InputInjection> injections);

    /// Low-level device trace backed by insys EventTrace. Recording is opt-in.
    bool startInputTrace(std::string* error = nullptr);
    void stopInputTrace();
    bool saveInputTrace(std::string_view path, std::string* error = nullptr) const;
    bool loadInputTrace(std::string_view path, std::string* error = nullptr);
    bool replayInputTrace(double speed = 1.0, std::string* error = nullptr);
    InputTraceInfo inputTraceInfo() const;

    /// Applies the current UI capture state to subsequent snapshots.
    void setUiCapture(bool pointer, bool keyboard, bool text);
    bool uiCapturesPointer() const noexcept;
    bool uiCapturesKeyboard() const noexcept;
    bool uiCapturesText() const noexcept;
    bool focused() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn
