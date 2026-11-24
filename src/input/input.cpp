#include <hbn/input/input.hpp>

#include <array>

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
        injectedDirty_ = false;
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
        initialized_ = false;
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
        return result;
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
    bool injectedDirty_ = false;
    bool initialized_ = false;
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

    bool initialized_ = false;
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

bool InputService::injectKey(char key, bool down) { return impl_->injectKey(key, down); }

} // namespace hbn
