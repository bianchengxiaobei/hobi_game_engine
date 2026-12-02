#include <hbn/input/input.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#if defined(HBN_HAS_INSYS)
#include <insys/actions/action_asset.h>
#include <insys/actions/action_state.h>
#include <insys/backend/glfw_backend.h>
#include <insys/backend/runtime.h>
#include <insys/low/event.h>
#include <insys/low/state_format.h>
#include <insys/system.h>
#include <insys/types.h>
#include <insys/update_type.h>
#endif

namespace hbn {

#if defined(HBN_HAS_INSYS)

namespace {

constexpr std::uint16_t keyToVirtualKey(insys::Key key) {
    using insys::Key;
    if (key >= Key::A && key <= Key::Z) {
        return static_cast<std::uint16_t>(0x41 + static_cast<int>(key) - static_cast<int>(Key::A));
    }
    if (key >= Key::Digit0 && key <= Key::Digit9) {
        return static_cast<std::uint16_t>(0x30 + static_cast<int>(key) -
                                          static_cast<int>(Key::Digit0));
    }
    if (key >= Key::F1 && key <= Key::F12) {
        return static_cast<std::uint16_t>(0x70 + static_cast<int>(key) - static_cast<int>(Key::F1));
    }
    if (key >= Key::Numpad0 && key <= Key::Numpad9) {
        return static_cast<std::uint16_t>(0x60 + static_cast<int>(key) -
                                          static_cast<int>(Key::Numpad0));
    }
    switch (key) {
    case Key::Space:
        return 0x20;
    case Key::Enter:
    case Key::NumpadEnter:
        return 0x0D;
    case Key::Escape:
        return 0x1B;
    case Key::Tab:
        return 0x09;
    case Key::Backspace:
        return 0x08;
    case Key::Delete:
        return 0x2E;
    case Key::Insert:
        return 0x2D;
    case Key::Home:
        return 0x24;
    case Key::End:
        return 0x23;
    case Key::PageUp:
        return 0x21;
    case Key::PageDown:
        return 0x22;
    case Key::ArrowUp:
        return 0x26;
    case Key::ArrowDown:
        return 0x28;
    case Key::ArrowLeft:
        return 0x25;
    case Key::ArrowRight:
        return 0x27;
    case Key::LeftShift:
    case Key::RightShift:
        return 0x10;
    case Key::LeftCtrl:
    case Key::RightCtrl:
        return 0x11;
    case Key::LeftAlt:
    case Key::RightAlt:
        return 0x12;
    case Key::LeftSuper:
    case Key::RightSuper:
        return 0x5B;
    case Key::Minus:
        return 0xBD;
    case Key::Equal:
        return 0xBB;
    case Key::LeftBracket:
        return 0xDB;
    case Key::RightBracket:
        return 0xDD;
    case Key::Backslash:
        return 0xDC;
    case Key::Semicolon:
        return 0xBA;
    case Key::Apostrophe:
        return 0xDE;
    case Key::Comma:
        return 0xBC;
    case Key::Period:
        return 0xBE;
    case Key::Slash:
        return 0xBF;
    case Key::Grave:
        return 0xC0;
    case Key::CapsLock:
        return 0x14;
    case Key::NumLock:
        return 0x90;
    case Key::ScrollLock:
        return 0x91;
    case Key::NumpadAdd:
        return 0x6B;
    case Key::NumpadSubtract:
        return 0x6D;
    case Key::NumpadMultiply:
        return 0x6A;
    case Key::NumpadDivide:
        return 0x6F;
    case Key::NumpadDecimal:
        return 0x6E;
    default:
        return 0;
    }
}

} // namespace

struct InputService::Impl {
    bool initialize(void* nativeWindow, std::string* error) {
        if (nativeWindow == nullptr) {
            if (error != nullptr) {
                *error = "input requires a native window";
            }
            return false;
        }

        settings_.useRawInput = false;
        settings_.useXInput = false;
        settings_.useHid = false;
        system_ = std::make_unique<insys::System>(runtime_, settings_);
        if (!backend_.initialize(static_cast<GLFWwindow*>(nativeWindow), runtime_,
                                 system_->manager())) {
            if (error != nullptr) {
                *error = "insys GLFW backend initialization failed";
            }
            system_.reset();
            return false;
        }

        actions_ = std::make_unique<insys::ActionAsset>("Player");
        insys::ActionMap& map = actions_->add_map("Player");
        map.add_action("Move", insys::ActionType::Value);
        map.add_action("Jump", insys::ActionType::Button);
        map.add_action("Fire", insys::ActionType::Button);
        map.add_composite_binding("Move", "2DVector(mode=0)");
        map.add_composite_part("Move", "up", "<Keyboard>/w");
        map.add_composite_part("Move", "down", "<Keyboard>/s");
        map.add_composite_part("Move", "left", "<Keyboard>/a");
        map.add_composite_part("Move", "right", "<Keyboard>/d");
        map.add_binding("Jump", "<Keyboard>/space");
        map.add_binding("Fire", "<Mouse>/leftButton");
        actions_->enable(system_->manager());

        move_ = actions_->find_action("Move");
        jump_ = actions_->find_action("Jump");
        fire_ = actions_->find_action("Fire");
        keyboard_ = static_cast<insys::Keyboard*>(system_->manager().device_by_layout("Keyboard"));
        if (move_ == nullptr || jump_ == nullptr || fire_ == nullptr || keyboard_ == nullptr) {
            backend_.shutdown();
            system_.reset();
            actions_.reset();
            if (error != nullptr) {
                *error = "input action setup failed";
            }
            return false;
        }

        keyBits_.fill(0);
        pendingText_.clear();
        injectedDirty_ = false;
        uiPointerCapture_ = false;
        uiKeyboardCapture_ = false;
        uiTextCapture_ = false;
        initialized_ = true;
        frame_ = 0;
        return true;
    }

    void shutdown() noexcept {
        if (initialized_ && actions_) {
            actions_->disable();
        }
        backend_.shutdown();
        actions_.reset();
        system_.reset();
        pendingText_.clear();
        initialized_ = false;
        uiPointerCapture_ = false;
        uiKeyboardCapture_ = false;
        uiTextCapture_ = false;
    }

    void update(double deltaTime) {
        if (!initialized_) {
            return;
        }
        (void)deltaTime;
        if (injectedDirty_) {
            const auto event = insys::low::make_state_event(
                insys::kFormatKeyboard, keyBits_.data(),
                static_cast<std::uint32_t>(keyBits_.size()), keyboard_->deviceId, runtime_.now());
            system_->manager().queue_event(
                reinterpret_cast<const insys::low::Event*>(event.data()));
            injectedDirty_ = false;
        }
        backend_.poll();
        system_->update(insys::UpdateType::Dynamic);
        pendingText_.assign(system_->manager().pending_text().begin(),
                            system_->manager().pending_text().end());
        system_->manager().clear_pending_text();
        ++frame_;
    }

    bool injectKey(char key, bool down) {
        if (!initialized_ || keyboard_ == nullptr) {
            return false;
        }
        insys::Key mapped{};
        switch (key) {
        case 'w':
        case 'W':
            mapped = insys::Key::W;
            break;
        case 'a':
        case 'A':
            mapped = insys::Key::A;
            break;
        case 's':
        case 'S':
            mapped = insys::Key::S;
            break;
        case 'd':
        case 'D':
            mapped = insys::Key::D;
            break;
        case ' ':
            mapped = insys::Key::Space;
            break;
        default:
            return false;
        }
        const std::uint32_t bit = static_cast<std::uint32_t>(mapped);
        const std::uint8_t mask = static_cast<std::uint8_t>(1u << (bit % 8));
        if (down) {
            keyBits_[bit / 8] |= mask;
        } else {
            keyBits_[bit / 8] &= static_cast<std::uint8_t>(~mask);
        }
        injectedDirty_ = true;
        return true;
    }

    InputSnapshot snapshot() const {
        InputSnapshot result;
        result.available = initialized_;
        result.frame = frame_;
        if (!initialized_) {
            return result;
        }

        result.move.x = move_->state->read_value<insys::Vector2>(*move_).x;
        result.move.y = move_->state->read_value<insys::Vector2>(*move_).y;
        result.jumpPressed = jump_->state->was_pressed_this_frame(*jump_);
        result.jumpReleased = jump_->state->was_released_this_frame(*jump_);
        result.jumpHeld = jump_->state->phase(*jump_) == insys::ActionPhase::Started ||
                          jump_->state->phase(*jump_) == insys::ActionPhase::Performed;
        result.firePressed = fire_->state->was_pressed_this_frame(*fire_);
        result.fireReleased = fire_->state->was_released_this_frame(*fire_);
        result.fireHeld = fire_->state->phase(*fire_) == insys::ActionPhase::Started ||
                          fire_->state->phase(*fire_) == insys::ActionPhase::Performed;

        if (uiKeyboardCapture_ || uiTextCapture_) {
            result.move = {};
            result.jumpPressed = false;
            result.jumpHeld = false;
            result.jumpReleased = false;
            result.firePressed = false;
            result.fireHeld = false;
            result.fireReleased = false;
        } else if (uiPointerCapture_) {
            result.firePressed = false;
            result.fireHeld = false;
            result.fireReleased = false;
        }
        return result;
    }

    InputUiFrame uiFrame() {
        InputUiFrame frame;
        frame.available = initialized_;
        if (!initialized_) {
            return frame;
        }

        auto& manager = system_->manager();
        if (runtime_.focus_state() != insys::FocusState::Normal) {
            frame.pointerAvailable = false;
            pendingText_.clear();
            return frame;
        }

        if (auto* mouse = static_cast<insys::Mouse*>(manager.device_by_layout("Mouse"))) {
            const std::uint8_t* state = mouse->current_state();
            if (state != nullptr && mouse->position() != nullptr) {
                const insys::Vector2 position = mouse->position()->read_vector2(state);
                frame.pointerAvailable = true;
                frame.pointerX = position.x;
                frame.pointerY = position.y;
                if (mouse->left_button() != nullptr && mouse->left_button()->read_bool(state)) {
                    frame.buttons |= kUiPointerLeft;
                }
                if (mouse->right_button() != nullptr && mouse->right_button()->read_bool(state)) {
                    frame.buttons |= kUiPointerRight;
                }
                if (mouse->middle_button() != nullptr && mouse->middle_button()->read_bool(state)) {
                    frame.buttons |= kUiPointerMiddle;
                }
                if (mouse->scroll() != nullptr) {
                    const insys::Vector2 scroll = mouse->scroll()->read_vector2(state);
                    frame.wheelX = scroll.x;
                    frame.wheelY = scroll.y;
                }
            }
        }

        if (auto* keyboard = static_cast<insys::Keyboard*>(manager.device_by_layout("Keyboard"))) {
            const std::uint8_t* state = keyboard->current_state();
            if (state != nullptr) {
                for (std::size_t index = 0; index < insys::kKeyCount; ++index) {
                    const auto key = static_cast<insys::Key>(index);
                    const insys::Control* control = keyboard->key_control(key);
                    if (control == nullptr || !control->read_bool(state)) {
                        continue;
                    }
                    const std::uint16_t virtualKey = keyToVirtualKey(key);
                    if (virtualKey != 0 && virtualKey < kUiKeyCount) {
                        frame.keys[virtualKey] = true;
                    }
                }
            }
        }

        if (auto* pad = static_cast<insys::Gamepad*>(manager.device_by_layout("Gamepad"))) {
            const std::uint8_t* state = pad->current_state();
            if (state != nullptr) {
                insys::Vector2 navigation;
                if (pad->dpad() != nullptr) {
                    navigation = pad->dpad()->read_vector2(state);
                }
                if (navigation.length() < 0.1f && pad->left_stick() != nullptr) {
                    navigation = pad->left_stick()->read_vector2(state);
                }
                if (navigation.length() >= 0.5f) {
                    if (std::abs(navigation.x) > std::abs(navigation.y)) {
                        frame.keys[navigation.x > 0.0f ? 0x27 : 0x25] = true;
                    } else {
                        frame.keys[navigation.y > 0.0f ? 0x26 : 0x28] = true;
                    }
                }
                if (pad->button("buttonSouth") != nullptr &&
                    pad->button("buttonSouth")->read_bool(state)) {
                    frame.keys[0x0D] = true;
                }
                if (pad->button("buttonEast") != nullptr &&
                    pad->button("buttonEast")->read_bool(state)) {
                    frame.keys[0x1B] = true;
                }
            }
        }

        for (const char32_t character : pendingText_) {
            if (character == U'\r' || character == U'\n') {
                continue;
            }
            if (character < 0x20 && character != U'\t') {
                continue;
            }
            frame.text.push_back(character);
        }
        pendingText_.clear();
        return frame;
    }

    void setUiCapture(bool pointer, bool keyboard, bool text) {
        uiPointerCapture_ = pointer;
        uiKeyboardCapture_ = keyboard;
        uiTextCapture_ = text;
    }

    insys::backend::Runtime runtime_;
    insys::Settings settings_;
    std::unique_ptr<insys::System> system_;
    insys::backend::GlfwBackend backend_;
    std::unique_ptr<insys::ActionAsset> actions_;
    insys::ActionDef* move_ = nullptr;
    insys::ActionDef* jump_ = nullptr;
    insys::ActionDef* fire_ = nullptr;
    insys::Keyboard* keyboard_ = nullptr;
    std::array<std::uint8_t, (insys::kKeyCount + 7) / 8> keyBits_{};
    std::vector<char32_t> pendingText_;
    bool injectedDirty_ = false;
    bool initialized_ = false;
    bool uiPointerCapture_ = false;
    bool uiKeyboardCapture_ = false;
    bool uiTextCapture_ = false;
    std::uint64_t frame_ = 0;
};

#else

struct InputService::Impl {
    bool initialize(void* nativeWindow, std::string* error) {
        (void)nativeWindow;
        if (error != nullptr) {
            *error = "insys input backend is unavailable";
        }
        return false;
    }

    void shutdown() noexcept {}
    void update(double deltaTime) { (void)deltaTime; }
    bool injectKey(char key, bool down) {
        (void)key;
        (void)down;
        return false;
    }
    InputSnapshot snapshot() const { return InputSnapshot{}; }
    InputUiFrame uiFrame() { return InputUiFrame{}; }
    void setUiCapture(bool pointer, bool keyboard, bool text) {
        (void)pointer;
        (void)keyboard;
        (void)text;
    }

    bool initialized_ = false;
    bool uiPointerCapture_ = false;
    bool uiKeyboardCapture_ = false;
    bool uiTextCapture_ = false;
};

#endif

InputService::InputService() : impl_(std::make_unique<Impl>()) {}

InputService::~InputService() { shutdown(); }

bool InputService::initialize(void* nativeWindow, std::string* error) {
    shutdown();
    return impl_->initialize(nativeWindow, error);
}

void InputService::shutdown() { impl_->shutdown(); }

bool InputService::initialized() const noexcept { return impl_->initialized_; }

void InputService::update(double deltaTime) { impl_->update(deltaTime); }

InputSnapshot InputService::snapshot() const { return impl_->snapshot(); }

InputUiFrame InputService::uiFrame() { return impl_->uiFrame(); }

bool InputService::injectKey(char key, bool down) { return impl_->injectKey(key, down); }

void InputService::setUiCapture(bool pointer, bool keyboard, bool text) {
    impl_->setUiCapture(pointer, keyboard, text);
}

bool InputService::uiCapturesPointer() const noexcept { return impl_->uiPointerCapture_; }

bool InputService::uiCapturesKeyboard() const noexcept { return impl_->uiKeyboardCapture_; }

bool InputService::uiCapturesText() const noexcept { return impl_->uiTextCapture_; }

} // namespace hbn
