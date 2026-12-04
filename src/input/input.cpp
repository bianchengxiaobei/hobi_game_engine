#include <hbn/input/input.hpp>

#include <hbn/core/log.hpp>
#include <hbn/platform/paths.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_HAS_INSYS) && HBN_HAS_INSYS
#include <insys/actions/action_asset.h>
#include <insys/actions/action_state.h>
#include <insys/actions/binding_override.h>
#include <insys/actions/rebinding.h>
#include <insys/actions/value_type.h>
#include <insys/asset/asset_loader.h>
#include <insys/backend/glfw_backend.h>
#include <insys/backend/runtime.h>
#include <insys/device_states.h>
#include <insys/event_trace.h>
#include <insys/input_listeners.h>
#include <insys/low/event.h>
#include <insys/low/state_format.h>
#include <insys/system.h>
#include <insys/types.h>
#include <insys/update_type.h>
#if defined(_WIN32)
#include <insys/backend/xinput_backend.h>
#endif
#endif

namespace hbn {

#if defined(HBN_HAS_INSYS) && HBN_HAS_INSYS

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

char asciiLower(char value) {
    return value >= 'A' && value <= 'Z' ? static_cast<char>(value - 'A' + 'a') : value;
}

bool equalsIgnoreCase(std::string_view left, std::string_view right) {
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left.size(); ++index) {
        if (asciiLower(left[index]) != asciiLower(right[index])) {
            return false;
        }
    }
    return true;
}

struct ActionNameHash {
    using is_transparent = void;

    std::size_t operator()(std::string_view value) const noexcept {
        std::size_t hash = 2166136261u;
        for (const char character : value) {
            hash ^= static_cast<std::size_t>(static_cast<unsigned char>(asciiLower(character)));
            hash *= 16777619u;
        }
        return hash;
    }
};

struct ActionNameEqual {
    using is_transparent = void;

    bool operator()(std::string_view left, std::string_view right) const noexcept {
        return equalsIgnoreCase(left, right);
    }
};

InputActionType toInputActionType(insys::ActionType type) {
    switch (type) {
    case insys::ActionType::Value:
        return InputActionType::Value;
    case insys::ActionType::PassThrough:
        return InputActionType::PassThrough;
    case insys::ActionType::Button:
    default:
        return InputActionType::Button;
    }
}

bool isPointerPath(std::string_view path) {
    return path.starts_with("<Mouse>") || path.starts_with("<Pointer>") ||
           path.starts_with("<Touch>");
}

bool matchesActionFilter(std::string_view map, std::string_view action, std::string_view filter) {
    if (filter.empty() || equalsIgnoreCase(action, filter)) {
        return true;
    }
    const std::size_t slash = filter.find('/');
    return slash != std::string_view::npos && equalsIgnoreCase(map, filter.substr(0, slash)) &&
           equalsIgnoreCase(action, filter.substr(slash + 1));
}

insys::Key toInsysKey(InputKey key) noexcept {
    using Native = insys::Key;
    using Public = InputKey;
    if (key >= Public::A && key <= Public::Z) {
        return static_cast<Native>(static_cast<int>(key) - static_cast<int>(Public::A));
    }
    if (key >= Public::Digit0 && key <= Public::Digit9) {
        return static_cast<Native>(static_cast<int>(Native::Digit0) + static_cast<int>(key) -
                                   static_cast<int>(Public::Digit0));
    }
    if (key >= Public::F1 && key <= Public::F12) {
        return static_cast<Native>(static_cast<int>(Native::F1) + static_cast<int>(key) -
                                   static_cast<int>(Public::F1));
    }
    if (key >= Public::Numpad0 && key <= Public::Numpad9) {
        return static_cast<Native>(static_cast<int>(Native::Numpad0) + static_cast<int>(key) -
                                   static_cast<int>(Public::Numpad0));
    }
    switch (key) {
    case Public::Space:
        return Native::Space;
    case Public::Enter:
        return Native::Enter;
    case Public::Escape:
        return Native::Escape;
    case Public::Tab:
        return Native::Tab;
    case Public::CapsLock:
        return Native::CapsLock;
    case Public::LeftShift:
        return Native::LeftShift;
    case Public::RightShift:
        return Native::RightShift;
    case Public::LeftCtrl:
        return Native::LeftCtrl;
    case Public::RightCtrl:
        return Native::RightCtrl;
    case Public::LeftAlt:
        return Native::LeftAlt;
    case Public::RightAlt:
        return Native::RightAlt;
    case Public::LeftSuper:
        return Native::LeftSuper;
    case Public::RightSuper:
        return Native::RightSuper;
    case Public::Backspace:
        return Native::Backspace;
    case Public::Delete:
        return Native::Delete;
    case Public::Insert:
        return Native::Insert;
    case Public::Home:
        return Native::Home;
    case Public::End:
        return Native::End;
    case Public::PageUp:
        return Native::PageUp;
    case Public::PageDown:
        return Native::PageDown;
    case Public::ArrowUp:
        return Native::ArrowUp;
    case Public::ArrowDown:
        return Native::ArrowDown;
    case Public::ArrowLeft:
        return Native::ArrowLeft;
    case Public::ArrowRight:
        return Native::ArrowRight;
    case Public::Minus:
        return Native::Minus;
    case Public::Equal:
        return Native::Equal;
    case Public::LeftBracket:
        return Native::LeftBracket;
    case Public::RightBracket:
        return Native::RightBracket;
    case Public::Backslash:
        return Native::Backslash;
    case Public::Semicolon:
        return Native::Semicolon;
    case Public::Apostrophe:
        return Native::Apostrophe;
    case Public::Comma:
        return Native::Comma;
    case Public::Period:
        return Native::Period;
    case Public::Slash:
        return Native::Slash;
    case Public::Grave:
        return Native::Grave;
    case Public::NumpadAdd:
        return Native::NumpadAdd;
    case Public::NumpadSubtract:
        return Native::NumpadSubtract;
    case Public::NumpadMultiply:
        return Native::NumpadMultiply;
    case Public::NumpadDivide:
        return Native::NumpadDivide;
    case Public::NumpadDecimal:
        return Native::NumpadDecimal;
    case Public::NumpadEnter:
        return Native::NumpadEnter;
    case Public::ScrollLock:
        return Native::ScrollLock;
    case Public::NumLock:
        return Native::NumLock;
    case Public::PrintScreen:
    case Public::Pause:
    case Public::Unknown:
    case Public::Count:
    default:
        return Native::Count;
    }
}

const char* mouseButtonControlName(InputMouseButton button) noexcept {
    switch (button) {
    case InputMouseButton::Left:
        return "leftButton";
    case InputMouseButton::Right:
        return "rightButton";
    case InputMouseButton::Middle:
        return "middleButton";
    case InputMouseButton::X1:
        return "forwardButton";
    case InputMouseButton::X2:
        return "backButton";
    default:
        return nullptr;
    }
}

const char* gamepadButtonControlName(InputGamepadButton button) noexcept {
    switch (button) {
    case InputGamepadButton::South:
        return "buttonSouth";
    case InputGamepadButton::East:
        return "buttonEast";
    case InputGamepadButton::West:
        return "buttonWest";
    case InputGamepadButton::North:
        return "buttonNorth";
    case InputGamepadButton::LeftBumper:
        return "leftShoulder";
    case InputGamepadButton::RightBumper:
        return "rightShoulder";
    case InputGamepadButton::Back:
        return "select";
    case InputGamepadButton::Start:
        return "start";
    case InputGamepadButton::LeftStick:
        return "leftStickButton";
    case InputGamepadButton::RightStick:
        return "rightStickButton";
    default:
        return nullptr;
    }
}

std::uint32_t gamepadButtonBit(InputGamepadButton button) noexcept {
    switch (button) {
    case InputGamepadButton::South:
        return 1u << 6;
    case InputGamepadButton::East:
        return 1u << 5;
    case InputGamepadButton::West:
        return 1u << 7;
    case InputGamepadButton::North:
        return 1u << 4;
    case InputGamepadButton::LeftBumper:
        return 1u << 10;
    case InputGamepadButton::RightBumper:
        return 1u << 11;
    case InputGamepadButton::Back:
        return 1u << 13;
    case InputGamepadButton::Start:
        return 1u << 12;
    case InputGamepadButton::LeftStick:
        return 1u << 8;
    case InputGamepadButton::RightStick:
        return 1u << 9;
    case InputGamepadButton::DPadUp:
        return 1u << 0;
    case InputGamepadButton::DPadDown:
        return 1u << 1;
    case InputGamepadButton::DPadLeft:
        return 1u << 2;
    case InputGamepadButton::DPadRight:
        return 1u << 3;
    default:
        return 0;
    }
}

bool writeTextAtomically(const std::filesystem::path& path, const std::string_view text,
                         std::string* error) {
    std::error_code code;
    const std::filesystem::path parent = path.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, code);
        if (code) {
            *error = "cannot create overrides directory: " + code.message();
            return false;
        }
    }
    const std::filesystem::path temp = path.string() + ".tmp";
    {
        std::ofstream stream(temp, std::ios::binary | std::ios::trunc);
        if (!stream) {
            *error = "cannot open overrides temporary file";
            return false;
        }
        stream.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!stream) {
            std::filesystem::remove(temp, code);
            *error = "cannot write overrides temporary file";
            return false;
        }
    }

    const std::filesystem::path backup = path.string() + ".bak";
    std::filesystem::remove(backup, code);
    const bool exists = std::filesystem::exists(path, code);
    if (exists) {
        std::filesystem::rename(path, backup, code);
        if (code) {
            std::filesystem::remove(temp, code);
            *error = "cannot replace overrides: " + code.message();
            return false;
        }
    }
    std::filesystem::rename(temp, path, code);
    if (code) {
        if (exists) {
            std::error_code restoreError;
            std::filesystem::rename(backup, path, restoreError);
        }
        std::filesystem::remove(temp, code);
        *error = "cannot activate overrides: " + code.message();
        return false;
    }
    if (exists) {
        std::filesystem::remove(backup, code);
    }
    return true;
}

constexpr std::size_t kMaxInputActionEvents = 64;

bool bytesLookLikeJson(std::span<const std::uint8_t> bytes) {
    std::size_t index = 0;
    if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
        index = 3;
    }
    while (index < bytes.size() && (bytes[index] == ' ' || bytes[index] == '\t' ||
                                    bytes[index] == '\r' || bytes[index] == '\n')) {
        ++index;
    }
    return index < bytes.size() && bytes[index] == '{';
}

bool loadActionAssetBytes(std::span<const std::uint8_t> bytes, InputActionAsset& asset,
                          std::string* error) {
    if (bytesLookLikeJson(bytes)) {
        const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return InputActionAsset::loadFromJson(text, asset, error);
    }
    return InputActionAsset::loadFromBinary(bytes, asset, error);
}

bool loadBuiltInActionAsset(InputActionAsset& asset, std::string* error) {
    std::string loadError;
    if (!InputActionAsset::loadFromDefault(asset, &loadError)) {
        if (error != nullptr) {
            *error = "cannot load built-in input action asset: " + loadError;
        }
        return false;
    }
    return true;
}

std::string firstValidationError(const InputValidationReport& report) {
    for (const InputValidationIssue& issue : report.issues) {
        if (issue.severity == InputValidationIssue::Severity::Error) {
            return issue.path + ": " + issue.message;
        }
    }
    return "unknown validation error";
}

bool loadConfiguredActionAsset(const InputConfig& config, InputActionAsset& asset,
                               std::string& source, std::string* error) {
    std::string loadError;
    if (!config.actionAssetBytes.empty()) {
        source = "bytes";
        if (!loadActionAssetBytes(config.actionAssetBytes, asset, &loadError)) {
            if (error != nullptr) {
                *error = "cannot load input action asset from bytes: " + loadError;
            }
            return false;
        }
    } else if (!config.actionAssetPath.empty()) {
        source = config.actionAssetPath;
        if (!InputActionAsset::loadFromFile(config.actionAssetPath, asset, &loadError)) {
            std::error_code existsError;
            const bool exists = std::filesystem::exists(config.actionAssetPath, existsError);
            if (!exists && !existsError && !config.requireActionAsset) {
                HBN_LOG_WARN("input") << "input action asset '" << config.actionAssetPath
                                      << "' not found; using built-in asset";
                source = "builtin";
                if (!loadBuiltInActionAsset(asset, error)) {
                    return false;
                }
            } else if (config.requireActionAsset) {
                if (error != nullptr) {
                    *error = "required input action asset '" + config.actionAssetPath +
                             "': " + loadError;
                }
                return false;
            } else {
                if (error != nullptr) {
                    *error = "cannot load input action asset '" + config.actionAssetPath +
                             "': " + loadError;
                }
                return false;
            }
        }
    } else {
        if (config.requireActionAsset) {
            if (error != nullptr) {
                *error = "input action asset is required but neither path nor bytes were provided";
            }
            return false;
        }
        source = "builtin";
        if (!loadBuiltInActionAsset(asset, error)) {
            return false;
        }
    }

    const InputValidationReport report = asset.validate();
    if (!report.ok()) {
        if (error != nullptr) {
            *error = "input action asset '" + source +
                     "' validation failed: " + firstValidationError(report);
        }
        return false;
    }
    return true;
}

bool buildRuntimeActionAsset(const InputActionAsset& asset,
                             std::unique_ptr<insys::ActionAsset>& out, std::string* error) {
    std::vector<std::uint8_t> bytes;
    std::string bakeError;
    if (!asset.toBinary(bytes, &bakeError)) {
        if (error != nullptr) {
            *error = "cannot bake input action asset: " + bakeError;
        }
        return false;
    }
    try {
        const std::string_view binary(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        out = std::make_unique<insys::ActionAsset>(
            insys::asset::AssetLoader::load_from_binary(binary));
        return true;
    } catch (const std::exception& exception) {
        if (error != nullptr) {
            *error = std::string("cannot create runtime input action asset: ") + exception.what();
        }
        return false;
    }
}

} // namespace

struct InputService::Impl {
    struct InjectionOverlay {
        bool active = false;
        bool hasButton = false;
        bool button = false;
        bool hasValue = false;
        float value = 0.0f;
        bool hasAxis = false;
        InputVector2 axis{};
        bool previousHeld = false;
        bool pressed = false;
        bool held = false;
        bool released = false;
        float outputValue = 0.0f;
        InputVector2 outputAxis{};
    };

    struct PlayerLookup {
        std::vector<insys::ActionDef*> actionByHandle;
        std::unordered_map<std::string, InputActionHandle, ActionNameHash, ActionNameEqual>
            actionByName;
        std::vector<std::uint8_t> actionPointerBound;
        std::vector<std::uint8_t> actionUiMap;
        std::vector<InjectionOverlay> injectionOverlay;
        std::string currentActionMap;
    };

    struct ExtraPlayer {
        std::unique_ptr<insys::ActionAsset> actions;
        PlayerLookup lookup;
        InputGamepadState rawGamepad;
    };

    bool initialize(const InputConfig& config, void* nativeWindow, std::string* error) {
        const bool headless = nativeWindow == nullptr;
        if (headless && !config.enableInHeadless) {
            if (error != nullptr) {
                *error = "input requires a native window";
            }
            return false;
        }

        settings_.useRawInput = !headless && config.backends.rawInput;
        settings_.useXInput = !headless && config.backends.xinput;
        settings_.useHid = !headless && config.backends.hid;
        system_ = std::make_unique<insys::System>(runtime_, settings_);

        playerCount_ = std::max<std::uint32_t>(1, config.localPlayers);
        if (headless) {
            insys::DeviceDescription keyboardDescription;
            keyboardDescription.interfaceName = "Keyboard";
            keyboardDescription.deviceClass = "Keyboard";
            keyboardDescription.product = "Keyboard";
            keyboard_ = static_cast<insys::Keyboard*>(
                system_->manager().create_device("Keyboard", keyboardDescription));
            if (keyboard_ == nullptr) {
                shutdown();
                if (error != nullptr) {
                    *error = "headless input device setup failed";
                }
                return false;
            }
            for (std::uint32_t player = 0; playerCount_ > 1 && player < playerCount_; ++player) {
                insys::DeviceDescription gamepadDescription;
                gamepadDescription.interfaceName = "Gamepad";
                gamepadDescription.deviceClass = "Gamepad";
                gamepadDescription.product = player == 0
                                                 ? std::string("Injected Gamepad 0")
                                                 : "Injected Gamepad " + std::to_string(player);
                (void)system_->manager().create_device("Gamepad", gamepadDescription);
            }
        } else {
            if (!backend_.initialize(static_cast<GLFWwindow*>(nativeWindow), runtime_,
                                     system_->manager())) {
                shutdown();
                if (error != nullptr) {
                    *error = "insys GLFW backend initialization failed";
                }
                return false;
            }
            keyboard_ =
                static_cast<insys::Keyboard*>(system_->manager().device_by_layout("Keyboard"));
#if defined(_WIN32)
            if (config.backends.xinput) {
                xinputBackend_ = std::make_unique<insys::backend::XInputBackend>();
                if (xinputBackend_->initialize(runtime_, system_->manager())) {
                    backend_.set_skip_xinput_gamepads(true);
                } else {
                    xinputBackend_.reset();
                }
            }
#endif
        }

        refreshGamepadDevices();
        InputActionAsset configuredAsset;
        std::string assetSource;
        if (!loadConfiguredActionAsset(config, configuredAsset, assetSource, error)) {
            shutdown();
            return false;
        }
        if (!buildRuntimeActionAsset(configuredAsset, actions_, error)) {
            shutdown();
            return false;
        }
        configureActionAsset(*actions_, 0, config.defaultActionMap);
        extraPlayers_.clear();
        extraPlayers_.resize(playerCount_ > 0 ? playerCount_ - 1 : 0);
        for (std::uint32_t player = 1; player < playerCount_; ++player) {
            ExtraPlayer& extra = extraPlayers_[player - 1];
            extra.actions = std::make_unique<insys::ActionAsset>(actions_->clone());
            configureActionAsset(*extra.actions, player, config.defaultActionMap);
        }
        HBN_LOG_INFO("input") << "input action asset: " << assetSource
                              << " players=" << playerCount_;

        move_ = actions_->find_action("Move");
        jump_ = actions_->find_action("Jump");
        fire_ = actions_->find_action("Fire");
        if (keyboard_ == nullptr) {
            shutdown();
            if (error != nullptr) {
                *error = "input action setup failed";
            }
            return false;
        }

        rebuildActionLookup(*actions_, primary_, 0);
        for (std::uint32_t player = 1; player < playerCount_; ++player) {
            ExtraPlayer& extra = extraPlayers_[player - 1];
            rebuildActionLookup(*extra.actions, extra.lookup, player);
        }
        connectActionEvents(*actions_, 0);
        for (std::uint32_t player = 1; player < playerCount_; ++player) {
            ExtraPlayer& extra = extraPlayers_[player - 1];
            connectActionEvents(*extra.actions, player);
        }
        queuedInjections_.clear();
        injectionWarnedUnknown_.clear();
        bindingOverridesPath_ = config.bindingOverridesPath;
        rebind_.reset();
        rebindResult_ = {};
        keyBits_.fill(0);
        pendingText_.clear();
        injectedDirty_ = false;
        uiPointerCapture_ = false;
        uiKeyboardCapture_ = false;
        uiTextCapture_ = false;

        eventCount_ = 0;
        eventOverflowWarned_ = false;
        frame_ = 0;
        initialized_ = true;
        deviceChangeListenerId_ = system_->add_device_change_listener(
            [this](insys::Device* device, insys::DeviceChange change) {
                handleDeviceChange(device, change);
            });
        lastFocused_ = runtime_.focus_state() == insys::FocusState::Normal;
        deviceStateDirty_ = false;
        captureRawState();
        logBackendStatus(config, headless);
        return true;
    }

    void shutdown() noexcept {
        initialized_ = false;
        if (system_ != nullptr && deviceChangeListenerId_ != 0) {
            system_->remove_device_change_listener(deviceChangeListenerId_);
            deviceChangeListenerId_ = 0;
        }
        if (actions_) {
            actions_->disable();
        }
        for (ExtraPlayer& extra : extraPlayers_) {
            if (extra.actions) {
                extra.actions->disable();
            }
        }
#if defined(_WIN32)
        xinputBackend_.reset();
#endif
        backend_.shutdown();
        rebind_.reset();
        rebindResult_ = {};
        bindingOverridesPath_.clear();
        trace_.reset();
        actions_.reset();
        extraPlayers_.clear();
        system_.reset();
        primary_ = {};
        queuedInjections_.clear();
        injectionWarnedUnknown_.clear();
        move_ = nullptr;
        jump_ = nullptr;
        fire_ = nullptr;
        keyboard_ = nullptr;
        rawMouse_ = {};
        rawGamepads_.clear();
        gamepadDevices_.clear();
        injectedGamepads_.clear();
        injectedGamepadDirty_.clear();
        playerCount_ = 0;
        keyboardAvailable_ = false;
        keyBits_.fill(0);
        keyDown_.fill(0);
        keyPressed_.fill(0);
        keyReleased_.fill(0);
        pendingText_.clear();
        injectedDirty_ = false;
        injectedMouse_ = {};
        injectedMouseDirty_ = false;
        initialized_ = false;
        uiPointerCapture_ = false;
        uiKeyboardCapture_ = false;
        uiTextCapture_ = false;
        lastFocused_ = false;
        deviceStateDirty_ = false;
        eventCount_ = 0;
        eventOverflowWarned_ = false;
        frame_ = 0;
    }

    void logBackendStatus(const InputConfig& config, bool headless) const {
        if (headless) {
            HBN_LOG_INFO("input") << "headless input initialized";
            return;
        }

        const bool rawAvailable = backend_.raw_input_enabled();
        const bool hidAvailable = backend_.hid_enabled();
        std::string unavailable;
        if (config.backends.rawInput && !rawAvailable) {
            unavailable += "raw input unavailable; ";
        }
        if (config.backends.hid && !hidAvailable) {
            unavailable += "HID backend unavailable; ";
        }
#if defined(_WIN32)
        const bool xinputAvailable = xinputBackend_ != nullptr;
        if (config.backends.xinput && !xinputAvailable) {
            unavailable += "XInput backend unavailable; ";
        }
#else
        const bool xinputAvailable = false;
        if (config.backends.xinput) {
            unavailable += "XInput is only available on Windows; ";
        }
#endif
        if (!unavailable.empty()) {
            unavailable.resize(unavailable.size() - 2);
            HBN_LOG_WARN("input") << unavailable;
        }
        HBN_LOG_INFO("input") << "backends raw=" << (rawAvailable ? "on" : "off")
                              << " xinput=" << (xinputAvailable ? "on" : "off")
                              << " hid=" << (hidAvailable ? "on" : "off");
    }

    PlayerLookup& lookupFor(std::uint32_t player) {
        return player == 0 ? primary_ : extraPlayers_[player - 1].lookup;
    }

    const PlayerLookup& lookupFor(std::uint32_t player) const {
        return player == 0 ? primary_ : extraPlayers_[player - 1].lookup;
    }

    insys::ActionAsset* assetFor(std::uint32_t player) {
        if (player == 0) {
            return actions_.get();
        }
        if (player - 1 >= extraPlayers_.size()) {
            return nullptr;
        }
        return extraPlayers_[player - 1].actions.get();
    }

    const insys::ActionAsset* assetFor(std::uint32_t player) const {
        if (player == 0) {
            return actions_.get();
        }
        if (player - 1 >= extraPlayers_.size()) {
            return nullptr;
        }
        return extraPlayers_[player - 1].actions.get();
    }

    std::vector<insys::Device*> devicesForPlayer(std::uint32_t player) const {
        std::vector<insys::Device*> devices;
        if (player == 0) {
            if (keyboard_ != nullptr) {
                devices.push_back(keyboard_);
            }
            if (system_ != nullptr) {
                if (insys::Device* mouse = system_->manager().device_by_layout("Mouse")) {
                    devices.push_back(mouse);
                }
            }
        }
        if (player < gamepadDevices_.size() && gamepadDevices_[player] != nullptr) {
            devices.push_back(gamepadDevices_[player]);
        }
        return devices;
    }

    void refreshGamepadDevices() {
        std::vector<insys::Gamepad*> available;
        if (system_ != nullptr) {
            for (insys::Device* device : system_->manager().devices()) {
                if (device == nullptr) {
                    continue;
                }
                for (const std::string& layout : device->layoutLineage) {
                    if (layout == "Gamepad") {
                        available.push_back(static_cast<insys::Gamepad*>(device));
                        break;
                    }
                }
            }
        }

        gamepadDevices_.resize(playerCount_, nullptr);
        rawGamepads_.resize(playerCount_);
        injectedGamepads_.resize(playerCount_);
        injectedGamepadDirty_.resize(playerCount_, 0);
        for (insys::Gamepad*& assigned : gamepadDevices_) {
            if (assigned != nullptr &&
                std::find(available.begin(), available.end(), assigned) == available.end()) {
                assigned = nullptr;
            }
        }
        for (insys::Gamepad* candidate : available) {
            if (std::find(gamepadDevices_.begin(), gamepadDevices_.end(), candidate) !=
                gamepadDevices_.end()) {
                continue;
            }
            const auto slot = std::find(gamepadDevices_.begin(), gamepadDevices_.end(), nullptr);
            if (slot == gamepadDevices_.end()) {
                break;
            }
            *slot = candidate;
        }
    }

    void applyDeviceFilters() {
        if (actions_ == nullptr) {
            return;
        }
        actions_->devices = devicesForPlayer(0);
        if (actions_->state() != nullptr) {
            (void)actions_->re_resolve();
        }
        for (std::uint32_t player = 1; player < playerCount_ && player <= extraPlayers_.size();
             ++player) {
            ExtraPlayer& extra = extraPlayers_[player - 1];
            if (extra.actions == nullptr) {
                continue;
            }
            extra.actions->devices = devicesForPlayer(player);
            if (extra.actions->state() != nullptr) {
                (void)extra.actions->re_resolve();
            }
        }
    }

    void configureActionAsset(insys::ActionAsset& asset, std::uint32_t player,
                              std::string_view defaultActionMap) {
        asset.devices = devicesForPlayer(player);
        asset.enable(system_->manager());
        std::string& currentMap = lookupFor(player).currentActionMap;
        currentMap.clear();
        insys::ActionMap* defaultMap =
            defaultActionMap.empty() ? nullptr : asset.find_map(defaultActionMap);
        if (defaultMap != nullptr) {
            for (insys::ActionMap& map : asset.maps) {
                map.disable();
            }
            defaultMap->enable(system_->manager());
            currentMap = defaultMap->name;
        } else {
            if (insys::ActionMap* uiMap = asset.find_map("UI")) {
                uiMap->disable();
            }
            for (const insys::ActionMap& map : asset.maps) {
                if (map.enabled()) {
                    currentMap = map.name;
                    break;
                }
            }
        }
    }

    void rebuildActionLookup(insys::ActionAsset& asset, PlayerLookup& lookup,
                             std::uint32_t player) {
        lookup.actionByHandle.clear();
        lookup.actionByName.clear();
        lookup.actionPointerBound.clear();
        lookup.actionUiMap.clear();
        lookup.injectionOverlay.clear();

        int maxActionIndex = -1;
        std::size_t actionCount = 0;
        for (const insys::ActionMap& map : asset.maps) {
            for (const insys::ActionDef& action : map.actions) {
                maxActionIndex = std::max(maxActionIndex, action.actionIndex);
                ++actionCount;
            }
        }
        if (maxActionIndex < 0) {
            return;
        }

        const std::size_t handleCount = static_cast<std::size_t>(maxActionIndex) + 1;
        lookup.actionByHandle.assign(handleCount, nullptr);
        lookup.actionPointerBound.assign(handleCount, 0);
        lookup.actionUiMap.assign(handleCount, 0);
        lookup.injectionOverlay.assign(handleCount, {});
        lookup.actionByName.reserve(actionCount * 2);

        for (insys::ActionMap& map : asset.maps) {
            const bool uiMap = equalsIgnoreCase(map.name, "UI");
            for (insys::ActionDef& action : map.actions) {
                if (action.actionIndex < 0 ||
                    static_cast<std::size_t>(action.actionIndex) >= handleCount) {
                    continue;
                }
                const std::size_t index = static_cast<std::size_t>(action.actionIndex);
                InputActionHandle handle;
                handle.value = ((player + 1u) << 24u) | (static_cast<std::uint32_t>(index) + 1u);
                lookup.actionByHandle[index] = &action;
                lookup.actionUiMap[index] = uiMap ? 1 : 0;
                lookup.actionByName.emplace(action.name, handle);
                if (action.id.valid()) {
                    lookup.actionByName.emplace(action.id.to_string(), handle);
                }
                for (const insys::Binding& binding : map.bindings) {
                    if (!equalsIgnoreCase(binding.action, action.name)) {
                        continue;
                    }
                    if (isPointerPath(binding.effective_path())) {
                        lookup.actionPointerBound[index] = 1;
                        break;
                    }
                }
            }
        }
    }
    bool shouldSuppressActionEvent(const insys::ActionDef& action, std::uint32_t player) const {
        if (!uiKeyboardCapture_ && !uiTextCapture_ && !uiPointerCapture_) {
            return false;
        }
        if (action.actionIndex < 0 || player >= playerCount_) {
            return uiKeyboardCapture_ || uiTextCapture_;
        }
        const PlayerLookup& lookup = lookupFor(player);
        const std::size_t index = static_cast<std::size_t>(action.actionIndex);
        if (index >= lookup.actionUiMap.size()) {
            return uiKeyboardCapture_ || uiTextCapture_;
        }
        if (lookup.actionUiMap[index] != 0) {
            return false;
        }
        return uiKeyboardCapture_ || uiTextCapture_ ||
               (uiPointerCapture_ && lookup.actionPointerBound[index] != 0);
    }

    void enqueueActionEvent(InputActionEventType type, const insys::CallbackContext& context,
                            std::uint32_t player) {
        if (!initialized_ || context.action == nullptr ||
            shouldSuppressActionEvent(*context.action, player)) {
            return;
        }
        if (eventCount_ >= kMaxInputActionEvents) {
            if (!eventOverflowWarned_) {
                HBN_LOG_WARN("input") << "action event queue overflow; dropping events";
                eventOverflowWarned_ = true;
            }
            return;
        }

        InputActionEvent& event = eventStorage_[eventCount_++];
        event.type = type;
        event.action.assign(context.action->name);
        event.player = player;
        event.value = 0.0f;
        event.axis = {};
        event.frame = frame_;

        if (context.state != nullptr) {
            switch (context.state->value_type(*context.action)) {
            case insys::ValueType::Vector2: {
                const insys::Vector2 value = context.read_value<insys::Vector2>();
                event.axis = InputVector2{value.x, value.y};
                break;
            }
            case insys::ValueType::Float:
                event.value = context.read_value<float>();
                break;
            case insys::ValueType::Int:
                event.value = static_cast<float>(context.read_value<std::int32_t>());
                break;
            case insys::ValueType::Double:
                event.value = static_cast<float>(context.read_value<double>());
                break;
            default:
                break;
            }
        }
    }

    void connectActionEvents(insys::ActionAsset& asset, std::uint32_t player) {
        std::size_t maxActionNameLength = 0;
        for (insys::ActionMap& map : asset.maps) {
            for (insys::ActionDef& action : map.actions) {
                maxActionNameLength = std::max(maxActionNameLength, action.name.size());
                action.started = [this, player](const insys::CallbackContext& context) {
                    enqueueActionEvent(InputActionEventType::Started, context, player);
                };
                action.performed = [this, player](const insys::CallbackContext& context) {
                    enqueueActionEvent(InputActionEventType::Performed, context, player);
                };
                action.canceled = [this, player](const insys::CallbackContext& context) {
                    enqueueActionEvent(InputActionEventType::Canceled, context, player);
                };
            }
        }
        for (InputActionEvent& event : eventStorage_) {
            event.action.reserve(maxActionNameLength);
        }
    }

    bool supportsPlayer(std::uint32_t player) const {
        return initialized_ && player < playerCount_;
    }

    std::uint32_t localPlayerCount() const { return initialized_ ? playerCount_ : 0; }

    void handleDeviceChange(insys::Device* device, insys::DeviceChange change) {
        if (!initialized_) {
            return;
        }
        if ((change == insys::DeviceChange::Removed ||
             change == insys::DeviceChange::Disconnected) &&
            device == keyboard_) {
            keyboard_ = nullptr;
            injectedDirty_ = false;
        }
        deviceStateDirty_ = true;
    }

    void resetTransientState() {
        rawMouse_ = {};
        for (InputGamepadState& gamepad : rawGamepads_) {
            gamepad = {};
        }
        keyboardAvailable_ = false;
        keyDown_.fill(0);
        keyPressed_.fill(0);
        keyReleased_.fill(0);
        keyBits_.fill(0);
        pendingText_.clear();
        injectedDirty_ = false;
        injectedMouse_ = {};
        injectedMouseDirty_ = false;
        for (InputGamepadState& gamepad : injectedGamepads_) {
            gamepad = {};
        }
        std::fill(injectedGamepadDirty_.begin(), injectedGamepadDirty_.end(), 0);
        if (system_ != nullptr) {
            keyboard_ =
                static_cast<insys::Keyboard*>(system_->manager().device_by_layout("Keyboard"));
            refreshGamepadDevices();
            applyDeviceFilters();
        } else {
            keyboard_ = nullptr;
        }
    }
    bool setActionMapEnabled(std::string_view mapName, bool enabled, std::uint32_t player) {
        insys::ActionAsset* asset = assetFor(player);
        if (!initialized_ || asset == nullptr || mapName.empty() || !supportsPlayer(player)) {
            return false;
        }
        insys::ActionMap* map = asset->find_map(mapName);
        if (map == nullptr) {
            return false;
        }
        PlayerLookup& lookup = lookupFor(player);
        if (enabled) {
            map->enable(system_->manager());
            if (lookup.currentActionMap.empty()) {
                lookup.currentActionMap = map->name;
            }
        } else {
            map->disable();
            if (equalsIgnoreCase(lookup.currentActionMap, map->name)) {
                lookup.currentActionMap.clear();
                for (const insys::ActionMap& candidate : asset->maps) {
                    if (candidate.enabled()) {
                        lookup.currentActionMap = candidate.name;
                        break;
                    }
                }
            }
        }
        return true;
    }

    bool switchActionMap(std::string_view mapName, std::uint32_t player) {
        insys::ActionAsset* asset = assetFor(player);
        if (!initialized_ || asset == nullptr || mapName.empty() || !supportsPlayer(player)) {
            return false;
        }
        insys::ActionMap* target = asset->find_map(mapName);
        if (target == nullptr) {
            return false;
        }
        for (insys::ActionMap& map : asset->maps) {
            map.disable();
        }
        target->enable(system_->manager());
        lookupFor(player).currentActionMap = target->name;
        return true;
    }

    std::string currentActionMap(std::uint32_t player) const {
        const insys::ActionAsset* asset = assetFor(player);
        if (!initialized_ || asset == nullptr || !supportsPlayer(player)) {
            return {};
        }
        const PlayerLookup& lookup = lookupFor(player);
        if (!lookup.currentActionMap.empty()) {
            for (const insys::ActionMap& map : asset->maps) {
                if (map.enabled() && equalsIgnoreCase(map.name, lookup.currentActionMap)) {
                    return map.name;
                }
            }
        }
        for (const insys::ActionMap& map : asset->maps) {
            if (map.enabled()) {
                return map.name;
            }
        }
        return {};
    }

    bool setControlScheme(std::string_view schemeName, std::uint32_t player) {
        insys::ActionAsset* asset = assetFor(player);
        if (!initialized_ || asset == nullptr || schemeName.empty() || !supportsPlayer(player)) {
            return false;
        }
        const insys::ControlScheme* scheme = nullptr;
        for (const insys::ControlScheme& candidate : asset->controlSchemes) {
            if (equalsIgnoreCase(candidate.name, schemeName) ||
                candidate.id.to_string() == schemeName) {
                scheme = &candidate;
                break;
            }
        }
        if (scheme == nullptr) {
            return false;
        }
        if (scheme->bindingGroup.empty()) {
            asset->bindingMask.reset();
        } else {
            insys::Binding mask;
            mask.groups = scheme->bindingGroup;
            asset->bindingMask = std::move(mask);
        }
        return asset->state() == nullptr || asset->re_resolve();
    }
    InputActionHandle findAction(std::string_view actionName, std::uint32_t player) const {
        if (!initialized_ || actionName.empty() || !supportsPlayer(player)) {
            return {};
        }
        const auto found = lookupFor(player).actionByName.find(actionName);
        return found != lookupFor(player).actionByName.end() ? found->second : InputActionHandle{};
    }

    InputActionState queryAction(const insys::ActionDef* action, std::uint32_t player) const {
        InputActionState result;
        const insys::ActionAsset* asset = assetFor(player);
        if (!initialized_ || action == nullptr || action->state == nullptr || asset == nullptr) {
            return result;
        }
        if (action->mapIndex >= 0) {
            const std::size_t mapIndex = static_cast<std::size_t>(action->mapIndex);
            if (mapIndex >= asset->maps.size() || !asset->maps[mapIndex].enabled()) {
                return result;
            }
        }
        if (!focused()) {
            result.available = true;
            return result;
        }

        const insys::ActionState& state = *action->state;
        const insys::ActionPhase phase = state.phase(*action);
        result.available = true;
        result.pressed =
            state.was_pressed_this_frame(*action) || state.was_performed_this_frame(*action);
        result.released = state.was_released_this_frame(*action);
        if (!result.released && state.manager != nullptr && action->actionIndex >= 0) {
            const insys::TriggerState* trigger = state.trigger_state(action->actionIndex);
            const std::uint32_t step = state.manager->update_step_count();
            result.released =
                step != 0 && trigger != nullptr && trigger->lastCanceledInUpdate == step;
        }
        result.held =
            phase == insys::ActionPhase::Started || phase == insys::ActionPhase::Performed;

        switch (state.value_type(*action)) {
        case insys::ValueType::Vector2: {
            const insys::Vector2 value = state.read_value<insys::Vector2>(*action);
            result.axis = InputVector2{value.x, value.y};
            break;
        }
        case insys::ValueType::Float:
            result.value = state.read_value<float>(*action);
            break;
        case insys::ValueType::Int:
            result.value = static_cast<float>(state.read_value<std::int32_t>(*action));
            break;
        case insys::ValueType::Double:
            result.value = static_cast<float>(state.read_value<double>(*action));
            break;
        default:
            break;
        }

        if (action->actionIndex >= 0) {
            const PlayerLookup& lookup = lookupFor(player);
            const std::size_t index = static_cast<std::size_t>(action->actionIndex);
            if (index < lookup.injectionOverlay.size() && lookup.injectionOverlay[index].active) {
                const InjectionOverlay& overlay = lookup.injectionOverlay[index];
                result.pressed = overlay.pressed;
                result.held = overlay.held;
                result.released = overlay.released;
                result.value = overlay.outputValue;
                result.axis = overlay.outputAxis;
            }
            if (index < lookup.actionPointerBound.size()) {
                const bool gameplayAction = lookup.actionUiMap[index] == 0;
                const bool pointerBlocked =
                    uiPointerCapture_ && lookup.actionPointerBound[index] != 0;
                const bool keyboardBlocked = uiKeyboardCapture_ || uiTextCapture_;
                if (gameplayAction && (pointerBlocked || keyboardBlocked)) {
                    result.pressed = false;
                    result.held = false;
                    result.released = false;
                    result.value = 0.0f;
                    result.axis = {};
                }
            }
        }
        return result;
    }

    InputActionState action(InputActionHandle handle) const {
        if (!initialized_ || handle.value == 0) {
            return {};
        }
        const std::uint32_t player = (handle.value >> 24u) - 1u;
        const std::uint32_t local = handle.value & 0x00FFFFFFu;
        if (local == 0 || !supportsPlayer(player)) {
            return {};
        }
        const PlayerLookup& lookup = lookupFor(player);
        const std::size_t index = static_cast<std::size_t>(local - 1u);
        if (index >= lookup.actionByHandle.size()) {
            return {};
        }
        return queryAction(lookup.actionByHandle[index], player);
    }

    std::vector<InputActionInfo> actions() const {
        std::vector<InputActionInfo> result;
        if (!initialized_ || !actions_) {
            return result;
        }
        for (const insys::ActionMap& map : actions_->maps) {
            for (const insys::ActionDef& action : map.actions) {
                InputActionInfo info;
                info.map = map.name;
                info.name = action.name;
                info.type = toInputActionType(action.type);
                info.controlType = action.expectedControlType;
                result.push_back(std::move(info));
            }
        }
        return result;
    }

    std::vector<InputBindingInfo> bindings(std::string_view actionName) const {
        std::vector<InputBindingInfo> result;
        if (!initialized_ || !actions_) {
            return result;
        }
        const insys::ActionState* state = actions_->state();
        for (const insys::ActionMap& map : actions_->maps) {
            for (std::size_t index = 0; index < map.bindings.size(); ++index) {
                const insys::Binding& binding = map.bindings[index];
                if (!matchesActionFilter(map.name, binding.action, actionName)) {
                    continue;
                }
                InputBindingInfo info;
                info.map = map.name;
                info.action = binding.action;
                info.id = binding.id.to_string();
                info.index = state != nullptr ? state->binding_global_index(map.mapIndex,
                                                                            static_cast<int>(index))
                                              : -1;
                info.path = std::string(binding.effective_path());
                info.defaultPath = binding.path;
                info.groups = binding.groups;
                info.processors = std::string(binding.effective_processors());
                info.interactions = std::string(binding.effective_interactions());
                info.composite = binding.isComposite;
                info.partOfComposite = binding.isPartOfComposite;
                result.push_back(std::move(info));
            }
        }
        return result;
    }

    void queueInjection(const InputInjection& injection) { queuedInjections_.push_back(injection); }

    void queueInjection(std::span<const InputInjection> injections) {
        queuedInjections_.insert(queuedInjections_.end(), injections.begin(), injections.end());
    }

    bool startInputTrace(std::string* error) {
        std::string ignoredError;
        if (error == nullptr) {
            error = &ignoredError;
        }
        if (!initialized_ || system_ == nullptr) {
            *error = "input service is not initialized";
            return false;
        }
        if (!trace_) {
            trace_ = std::make_unique<insys::EventTrace>();
        }
        trace_->disable();
        trace_->clear();
        trace_->attach(system_->manager());
        trace_->enable();
        if (!trace_->enabled()) {
            *error =
                trace_->last_error().empty() ? "input trace could not start" : trace_->last_error();
            return false;
        }
        return true;
    }

    void stopInputTrace() {
        if (trace_) {
            trace_->disable();
        }
    }

    bool saveInputTrace(std::string_view path, std::string* error) const {
        std::string ignoredError;
        if (error == nullptr) {
            error = &ignoredError;
        }
        if (!trace_) {
            *error = "input trace is not available";
            return false;
        }
        if (!trace_->save(std::filesystem::path(path))) {
            *error = trace_->last_error();
            return false;
        }
        return true;
    }

    bool loadInputTrace(std::string_view path, std::string* error) {
        std::string ignoredError;
        if (error == nullptr) {
            error = &ignoredError;
        }
        if (!initialized_ || system_ == nullptr) {
            *error = "input service is not initialized";
            return false;
        }
        if (!trace_) {
            trace_ = std::make_unique<insys::EventTrace>();
        }
        trace_->attach(system_->manager());
        if (!trace_->load(std::filesystem::path(path))) {
            *error = trace_->last_error();
            return false;
        }
        return true;
    }

    bool replayInputTrace(double speed, std::string* error) {
        std::string ignoredError;
        if (error == nullptr) {
            error = &ignoredError;
        }
        if (!initialized_ || system_ == nullptr || !trace_) {
            *error = "input trace is not loaded";
            return false;
        }
        trace_->attach(system_->manager());
        trace_->replay(system_->manager(), speed);
        if (!trace_->last_error().empty()) {
            *error = trace_->last_error();
            return false;
        }
        return true;
    }

    InputTraceInfo inputTraceInfo() const {
        InputTraceInfo info;
        if (trace_) {
            info.recording = trace_->enabled();
            info.events = trace_->event_count();
            info.bytes = trace_->total_bytes();
            info.droppedEvents = trace_->dropped_event_count();
            info.error = trace_->last_error();
        }
        return info;
    }

    void applyInjections() {
        for (const InputInjection& injection : queuedInjections_) {
            if (injection.action.empty() || !supportsPlayer(injection.player)) {
                continue;
            }
            if (!injection.hasButton && !injection.hasValue && !injection.hasAxis) {
                continue;
            }
            PlayerLookup& lookup = lookupFor(injection.player);
            const auto found = lookup.actionByName.find(injection.action);
            if (found == lookup.actionByName.end()) {
                if (injectionWarnedUnknown_.insert(injection.action).second) {
                    HBN_LOG_WARN("input")
                        << "injection for unknown action '" << injection.action << "'";
                }
                continue;
            }
            const std::uint32_t local = found->second.value & 0x00FFFFFFu;
            if (local == 0) {
                continue;
            }
            const std::size_t index = static_cast<std::size_t>(local - 1u);
            if (index >= lookup.injectionOverlay.size()) {
                continue;
            }

            InjectionOverlay& overlay = lookup.injectionOverlay[index];
            overlay.active = true;
            if (injection.hasButton) {
                overlay.hasButton = true;
                overlay.button = injection.button;
            }
            if (injection.hasValue) {
                overlay.hasValue = true;
                overlay.value = injection.value;
            }
            if (injection.hasAxis) {
                overlay.hasAxis = true;
                overlay.axis = injection.axis;
            }
        }

        for (std::uint32_t player = 0; player < playerCount_; ++player) {
            PlayerLookup& lookup = lookupFor(player);
            for (std::size_t index = 0; index < lookup.injectionOverlay.size(); ++index) {
                InjectionOverlay& overlay = lookup.injectionOverlay[index];
                if (!overlay.active) {
                    continue;
                }
                const insys::ActionDef* action =
                    index < lookup.actionByHandle.size() ? lookup.actionByHandle[index] : nullptr;
                if (action == nullptr) {
                    continue;
                }

                bool targetHeld = overlay.previousHeld;
                if (overlay.hasButton) {
                    targetHeld = overlay.button;
                } else if (overlay.hasValue) {
                    targetHeld = overlay.value != 0.0f;
                } else if (overlay.hasAxis) {
                    targetHeld = overlay.axis.x != 0.0f || overlay.axis.y != 0.0f;
                }

                overlay.pressed = targetHeld && !overlay.previousHeld;
                overlay.released = !targetHeld && overlay.previousHeld;
                overlay.held = targetHeld;
                overlay.previousHeld = targetHeld;

                if (action->type == insys::ActionType::Button) {
                    overlay.outputAxis = {};
                    if (overlay.hasButton) {
                        overlay.outputValue = overlay.button ? 1.0f : 0.0f;
                    } else if (overlay.hasValue) {
                        overlay.outputValue = overlay.value;
                    } else {
                        overlay.outputValue = targetHeld ? 1.0f : 0.0f;
                    }
                } else {
                    if (overlay.hasAxis) {
                        overlay.outputAxis = overlay.axis;
                    }
                    if (overlay.hasValue) {
                        overlay.outputValue = overlay.value;
                    } else if (overlay.hasButton) {
                        overlay.outputValue = overlay.button ? 1.0f : 0.0f;
                    }
                }
            }
        }
        queuedInjections_.clear();
    }
    void applyInjectedDeviceStates() {
        if (injectedMouseDirty_) {
            injectedMouseDirty_ = false;
            auto* mouse = static_cast<insys::Mouse*>(system_->manager().device_by_layout("Mouse"));
            if (mouse != nullptr) {
                insys::MouseState native;
                native.position = {injectedMouse_.position.x, injectedMouse_.position.y};
                native.delta = {injectedMouse_.delta.x, injectedMouse_.delta.y};
                native.scroll = {injectedMouse_.wheelX, injectedMouse_.wheelY};
                for (std::size_t index = 0; index < kInputMouseButtonCount; ++index) {
                    if (injectedMouse_.down[index]) {
                        native.buttons[index / 8] |= static_cast<std::uint8_t>(1u << (index % 8));
                    }
                }
                const auto event = insys::low::make_state_event(
                    insys::kFormatMouse, &native, static_cast<std::uint32_t>(sizeof(native)),
                    mouse->deviceId, runtime_.now());
                system_->manager().queue_event(
                    reinterpret_cast<const insys::low::Event*>(event.data()));
            }
        }

        for (std::uint32_t player = 0; player < playerCount_; ++player) {
            if (player >= injectedGamepadDirty_.size() || injectedGamepadDirty_[player] == 0) {
                continue;
            }
            injectedGamepadDirty_[player] = 0;
            if (player >= gamepadDevices_.size() || gamepadDevices_[player] == nullptr) {
                continue;
            }
            insys::Gamepad* pad = gamepadDevices_[player];
            insys::GamepadState native;
            for (std::size_t index = 0; index < kInputGamepadButtonCount; ++index) {
                if (injectedGamepads_[player].down[index]) {
                    native.buttons |= gamepadButtonBit(static_cast<InputGamepadButton>(index));
                }
            }
            native.leftStick = {
                injectedGamepads_[player].axes[static_cast<std::size_t>(InputGamepadAxis::LeftX)],
                injectedGamepads_[player].axes[static_cast<std::size_t>(InputGamepadAxis::LeftY)]};
            native.rightStick = {
                injectedGamepads_[player].axes[static_cast<std::size_t>(InputGamepadAxis::RightX)],
                injectedGamepads_[player].axes[static_cast<std::size_t>(InputGamepadAxis::RightY)]};
            native.leftTrigger = injectedGamepads_[player]
                                     .axes[static_cast<std::size_t>(InputGamepadAxis::LeftTrigger)];
            native.rightTrigger =
                injectedGamepads_[player]
                    .axes[static_cast<std::size_t>(InputGamepadAxis::RightTrigger)];
            const auto event = insys::low::make_state_event(
                insys::kFormatGamepad, &native, static_cast<std::uint32_t>(sizeof(native)),
                pad->deviceId, runtime_.now());
            system_->manager().queue_event(
                reinterpret_cast<const insys::low::Event*>(event.data()));
        }
    }
    void readGamepadState(insys::Gamepad* pad, InputGamepadState& gamepadState) const {
        if (pad == nullptr) {
            return;
        }
        const std::uint8_t* current = pad->current_state();
        if (current == nullptr) {
            return;
        }
        gamepadState.available = true;
        for (std::size_t index = 0; index < kInputGamepadButtonCount; ++index) {
            const char* controlName =
                gamepadButtonControlName(static_cast<InputGamepadButton>(index));
            if (controlName == nullptr) {
                continue;
            }
            const insys::Control* control = pad->find_control(controlName);
            if (control != nullptr) {
                gamepadState.down[index] = control->read_bool(current);
            }
        }
        if (const insys::Control* dpad = pad->dpad(); dpad != nullptr) {
            const insys::Vector2 value = dpad->read_vector2(current);
            constexpr float kDpadThreshold = 0.5f;
            gamepadState.down[static_cast<std::size_t>(InputGamepadButton::DPadUp)] =
                value.y > kDpadThreshold;
            gamepadState.down[static_cast<std::size_t>(InputGamepadButton::DPadDown)] =
                value.y < -kDpadThreshold;
            gamepadState.down[static_cast<std::size_t>(InputGamepadButton::DPadLeft)] =
                value.x < -kDpadThreshold;
            gamepadState.down[static_cast<std::size_t>(InputGamepadButton::DPadRight)] =
                value.x > kDpadThreshold;
        }
        if (pad->left_stick() != nullptr) {
            const insys::Vector2 value = pad->left_stick()->read_vector2(current);
            gamepadState.axes[static_cast<std::size_t>(InputGamepadAxis::LeftX)] = value.x;
            gamepadState.axes[static_cast<std::size_t>(InputGamepadAxis::LeftY)] = value.y;
        }
        if (pad->right_stick() != nullptr) {
            const insys::Vector2 value = pad->right_stick()->read_vector2(current);
            gamepadState.axes[static_cast<std::size_t>(InputGamepadAxis::RightX)] = value.x;
            gamepadState.axes[static_cast<std::size_t>(InputGamepadAxis::RightY)] = value.y;
        }
        if (pad->left_trigger() != nullptr) {
            gamepadState.axes[static_cast<std::size_t>(InputGamepadAxis::LeftTrigger)] =
                pad->left_trigger()->read_float(current);
        }
        if (pad->right_trigger() != nullptr) {
            gamepadState.axes[static_cast<std::size_t>(InputGamepadAxis::RightTrigger)] =
                pad->right_trigger()->read_float(current);
        }
    }

    void captureRawState() {
        if (runtime_.focus_state() != insys::FocusState::Normal) {
            rawMouse_ = {};
            for (InputGamepadState& gamepad : rawGamepads_) {
                gamepad = {};
            }
            keyboardAvailable_ = false;
            keyDown_.fill(0);
            keyPressed_.fill(0);
            keyReleased_.fill(0);
            return;
        }

        InputMouseState mouseState;
        if (system_ != nullptr) {
            if (auto* mouse =
                    static_cast<insys::Mouse*>(system_->manager().device_by_layout("Mouse"));
                mouse != nullptr) {
                const std::uint8_t* current = mouse->current_state();
                if (current != nullptr) {
                    mouseState.available = true;
                    if (mouse->position() != nullptr) {
                        const insys::Vector2 value = mouse->position()->read_vector2(current);
                        mouseState.position = InputVector2{value.x, value.y};
                    }
                    if (mouse->delta() != nullptr) {
                        const insys::Vector2 value = mouse->delta()->read_vector2(current);
                        mouseState.delta = InputVector2{value.x, value.y};
                    }
                    if (mouse->scroll() != nullptr) {
                        const insys::Vector2 value = mouse->scroll()->read_vector2(current);
                        mouseState.wheelX = value.x;
                        mouseState.wheelY = value.y;
                    }
                    for (std::size_t index = 0; index < kInputMouseButtonCount; ++index) {
                        const char* controlName =
                            mouseButtonControlName(static_cast<InputMouseButton>(index));
                        if (controlName == nullptr) {
                            continue;
                        }
                        const insys::Control* control = mouse->find_control(controlName);
                        if (control != nullptr) {
                            mouseState.down[index] = control->read_bool(current);
                        }
                    }
                }
            }
        }

        for (std::size_t index = 0; index < kInputMouseButtonCount; ++index) {
            mouseState.pressed[index] = mouseState.down[index] && !rawMouse_.down[index];
            mouseState.released[index] = !mouseState.down[index] && rawMouse_.down[index];
        }
        rawMouse_ = mouseState;

        for (std::uint32_t player = 0; player < playerCount_; ++player) {
            InputGamepadState gamepadState;
            insys::Gamepad* pad =
                player < gamepadDevices_.size() ? gamepadDevices_[player] : nullptr;
            readGamepadState(pad, gamepadState);
            for (std::size_t index = 0; index < kInputGamepadButtonCount; ++index) {
                gamepadState.pressed[index] =
                    gamepadState.down[index] && !rawGamepads_[player].down[index];
                gamepadState.released[index] =
                    !gamepadState.down[index] && rawGamepads_[player].down[index];
            }
            rawGamepads_[player] = gamepadState;
        }

        const auto previousKeys = keyDown_;
        keyDown_.fill(0);
        keyPressed_.fill(0);
        keyReleased_.fill(0);
        const bool keyboardAvailable =
            keyboard_ != nullptr && keyboard_->current_state() != nullptr;
        keyboardAvailable_ = keyboardAvailable;
        if (keyboardAvailable) {
            const std::uint8_t* current = keyboard_->current_state();
            for (std::size_t index = 0; index < keyDown_.size(); ++index) {
                const insys::Key native = toInsysKey(static_cast<InputKey>(index));
                if (native == insys::Key::Count) {
                    continue;
                }
                const insys::Control* control = keyboard_->key_control(native);
                if (control == nullptr) {
                    continue;
                }
                const bool down = control->read_bool(current);
                keyDown_[index] = down ? 1 : 0;
                keyPressed_[index] = down && previousKeys[index] == 0 ? 1 : 0;
                keyReleased_[index] = !down && previousKeys[index] != 0 ? 1 : 0;
            }
        }
    }

    InputMouseState mouse(std::uint32_t player) const {
        if (!initialized_ || !focused() || !supportsPlayer(player) || player != 0) {
            return {};
        }
        return rawMouse_;
    }

    InputKeyboardState keyboard(std::uint32_t player) const {
        InputKeyboardState result;
        if (!initialized_ || !focused() || !supportsPlayer(player) || player != 0) {
            return result;
        }
        result.available = keyboardAvailable_;
        return result;
    }

    InputGamepadState gamepad(std::uint32_t player) const {
        if (!initialized_ || !focused() || !supportsPlayer(player) ||
            player >= rawGamepads_.size()) {
            return {};
        }
        return rawGamepads_[player];
    }

    bool keyDown(InputKey key) const {
        const std::size_t index = static_cast<std::size_t>(key);
        return initialized_ && focused() && keyboardAvailable_ && index < keyDown_.size() &&
               keyDown_[index] != 0;
    }

    bool keyPressed(InputKey key) const {
        const std::size_t index = static_cast<std::size_t>(key);
        return initialized_ && focused() && keyboardAvailable_ && index < keyPressed_.size() &&
               keyPressed_[index] != 0;
    }

    bool keyReleased(InputKey key) const {
        const std::size_t index = static_cast<std::size_t>(key);
        return initialized_ && focused() && keyboardAvailable_ && index < keyReleased_.size() &&
               keyReleased_[index] != 0;
    }

    bool gamepadButtonDown(InputGamepadButton button, std::uint32_t player) const {
        const InputGamepadState state = gamepad(player);
        const std::size_t index = static_cast<std::size_t>(button);
        return state.available && index < kInputGamepadButtonCount && state.down[index];
    }

    float gamepadAxis(InputGamepadAxis axis, std::uint32_t player) const {
        const InputGamepadState state = gamepad(player);
        const std::size_t index = static_cast<std::size_t>(axis);
        return state.available && index < kInputGamepadAxisCount ? state.axes[index] : 0.0f;
    }

    bool focused() const {
        return initialized_ && runtime_.focus_state() == insys::FocusState::Normal;
    }

    std::span<const InputActionEvent> events() const {
        return std::span<const InputActionEvent>(eventStorage_.data(), eventCount_);
    }

    void update(double deltaTime) {
        if (!initialized_) {
            return;
        }
        eventCount_ = 0;
        ++frame_;
        (void)deltaTime;
        if (injectedDirty_ && keyboard_ != nullptr &&
            runtime_.focus_state() == insys::FocusState::Normal) {
            const auto event = insys::low::make_state_event(
                insys::kFormatKeyboard, keyBits_.data(),
                static_cast<std::uint32_t>(keyBits_.size()), keyboard_->deviceId, runtime_.now());
            system_->manager().queue_event(
                reinterpret_cast<const insys::low::Event*>(event.data()));
            injectedDirty_ = false;
        } else if (injectedDirty_) {
            injectedDirty_ = false;
        }
        backend_.poll();
#if defined(_WIN32)
        if (xinputBackend_) {
            xinputBackend_->poll();
        }
#endif

        const bool focusedNow = runtime_.focus_state() == insys::FocusState::Normal;
        if (focusedNow != lastFocused_) {
            lastFocused_ = focusedNow;
            resetTransientState();
        }
        if (deviceStateDirty_) {
            deviceStateDirty_ = false;
            resetTransientState();
        }
        if (focusedNow) {
            applyInjectedDeviceStates();
        }

        system_->update(insys::UpdateType::Dynamic);
        if (deviceStateDirty_) {
            deviceStateDirty_ = false;
            resetTransientState();
        }
        captureRawState();
        applyInjections();
        pendingText_.assign(system_->manager().pending_text().begin(),
                            system_->manager().pending_text().end());
        system_->manager().clear_pending_text();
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

    bool injectMouseState(const InputMouseState& state) {
        if (!initialized_ || system_ == nullptr) {
            return false;
        }
        if (system_->manager().device_by_layout("Mouse") == nullptr) {
            const bool wasDirty = deviceStateDirty_;
            insys::DeviceDescription description;
            description.interfaceName = "Mouse";
            description.deviceClass = "Mouse";
            description.product = "Injected Mouse";
            if (system_->manager().create_device("Mouse", description) == nullptr) {
                return false;
            }
            deviceStateDirty_ = wasDirty;
            applyDeviceFilters();
        }
        injectedMouse_ = state;
        injectedMouse_.available = true;
        injectedMouseDirty_ = true;
        return true;
    }

    bool injectGamepadState(const InputGamepadState& state, std::uint32_t player) {
        if (!initialized_ || system_ == nullptr || !supportsPlayer(player)) {
            return false;
        }
        if (player >= gamepadDevices_.size() || gamepadDevices_[player] == nullptr) {
            const bool wasDirty = deviceStateDirty_;
            insys::DeviceDescription description;
            description.interfaceName = "Gamepad";
            description.deviceClass = "Gamepad";
            description.product = player == 0 ? std::string("Injected Gamepad 0")
                                              : "Injected Gamepad " + std::to_string(player);
            insys::Device* created = system_->manager().create_device("Gamepad", description);
            if (created == nullptr) {
                return false;
            }
            deviceStateDirty_ = wasDirty;
            refreshGamepadDevices();
            if (player < gamepadDevices_.size()) {
                if (gamepadDevices_[player] != created) {
                    for (insys::Gamepad*& assigned : gamepadDevices_) {
                        if (assigned == created) {
                            assigned = nullptr;
                        }
                    }
                    gamepadDevices_[player] = static_cast<insys::Gamepad*>(created);
                }
            }
            applyDeviceFilters();
        }
        injectedGamepads_[player] = state;
        injectedGamepads_[player].available = true;
        injectedGamepadDirty_[player] = 1;
        return true;
    }

    InputSnapshot snapshot() const {
        InputSnapshot result;
        result.available = initialized_;
        result.frame = frame_;
        if (!initialized_) {
            return result;
        }

        const InputActionState move = queryAction(move_, 0);
        const InputActionState jump = queryAction(jump_, 0);
        const InputActionState fire = queryAction(fire_, 0);
        result.move = move.axis;
        result.jumpPressed = jump.pressed;
        result.jumpHeld = jump.held;
        result.jumpReleased = jump.released;
        result.firePressed = fire.pressed;
        result.fireHeld = fire.held;
        result.fireReleased = fire.released;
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

    bool startRebind(const InputRebindRequest& request, std::string* error) {
        std::string ignoredError;
        if (error == nullptr) {
            error = &ignoredError;
        }
        if (!initialized_ || actions_ == nullptr || system_ == nullptr) {
            *error = "input service is not initialized";
            return false;
        }
        if (request.player != 0) {
            *error = "input rebinding currently supports player 0 only";
            return false;
        }
        if (rebind_ != nullptr && rebind_->running()) {
            *error = "another input rebind is already running";
            return false;
        }

        insys::ActionDef* action = actions_->find_action(request.action);
        if (action == nullptr) {
            *error = "input action not found: " + request.action;
            return false;
        }
        const int mapIndex = action->mapIndex;
        if (mapIndex < 0 || mapIndex >= static_cast<int>(actions_->maps.size())) {
            *error = "input action map is unavailable";
            return false;
        }
        insys::ActionMap& map = actions_->maps[static_cast<std::size_t>(mapIndex)];

        int localIndex = -1;
        insys::Binding* binding = nullptr;
        if (!request.bindingId.empty()) {
            const insys::Guid id = insys::Guid::parse(request.bindingId);
            if (!id.valid()) {
                *error = "invalid binding id: " + request.bindingId;
                return false;
            }
            for (std::size_t index = 0; index < map.bindings.size(); ++index) {
                if (map.bindings[index].id == id) {
                    localIndex = static_cast<int>(index);
                    binding = &map.bindings[index];
                    break;
                }
            }
        } else if (request.bindingIndex >= 0) {
            int globalIndex = 0;
            for (insys::ActionMap& candidateMap : actions_->maps) {
                for (std::size_t index = 0; index < candidateMap.bindings.size(); ++index) {
                    if (globalIndex == request.bindingIndex) {
                        if (candidateMap.name == map.name) {
                            localIndex = static_cast<int>(index);
                            binding = &candidateMap.bindings[index];
                        }
                        break;
                    }
                    ++globalIndex;
                }
                if (binding != nullptr || globalIndex > request.bindingIndex) {
                    break;
                }
            }
        } else {
            for (std::size_t index = 0; index < map.bindings.size(); ++index) {
                if (equalsIgnoreCase(map.bindings[index].action, action->name)) {
                    localIndex = static_cast<int>(index);
                    binding = &map.bindings[index];
                    break;
                }
            }
        }
        if (binding == nullptr || localIndex < 0) {
            *error = "input binding not found";
            return false;
        }

        auto operation = std::make_unique<insys::RebindingOperation>();
        operation->with_action(*action);
        operation->with_target_binding(localIndex);
        if (!request.expectedControlLayout.empty()) {
            operation->with_expected_control_type(request.expectedControlLayout);
        }
        if (request.excludePointer) {
            operation->with_controls_excluding("<Mouse>/delta");
        }
        if (request.timeoutSeconds > 0.0f) {
            operation->with_timeout(request.timeoutSeconds);
        }
        operation->with_generalizing_path(true);
        operation->start();
        if (!operation->running()) {
            *error = "input rebind could not start";
            return false;
        }

        rebind_ = std::move(operation);
        rebindResult_ = {};
        rebindResult_.status = InputRebindStatus::Waiting;
        rebindResult_.action = action->name;
        rebindResult_.bindingId = binding->id.to_string();
        return true;
    }

    InputRebindResult pollRebind() {
        InputRebindResult result = rebindResult_;
        if (result.status != InputRebindStatus::Waiting) {
            rebindResult_ = {};
            return result;
        }
        if (rebind_ == nullptr) {
            result.status = InputRebindStatus::Canceled;
            rebindResult_ = {};
            return result;
        }
        if (rebind_->matched()) {
            result.status = InputRebindStatus::Completed;
            result.path = rebind_->matched_path();
            if (actions_ != nullptr) {
                for (const insys::ActionMap& map : actions_->maps) {
                    for (const insys::Binding& binding : map.bindings) {
                        if (binding.id.to_string() == result.bindingId) {
                            continue;
                        }
                        if (binding.effective_path() == result.path) {
                            result.conflicts.push_back(map.name + "/" + binding.action);
                        }
                    }
                }
            }
            for (const std::string& conflict : result.conflicts) {
                HBN_LOG_WARN("input")
                    << "rebind conflict: " << result.path << " already used by " << conflict;
            }
            rebind_.reset();
            rebindResult_ = {};
            return result;
        }
        if (!rebind_->running()) {
            result.status = InputRebindStatus::Canceled;
            rebind_.reset();
            rebindResult_ = {};
            return result;
        }
        return result;
    }

    void cancelRebind() {
        if (rebind_ != nullptr && rebindResult_.status == InputRebindStatus::Waiting) {
            rebind_->cancel();
            rebindResult_.status = InputRebindStatus::Canceled;
        }
    }

    bool findBindingById(std::string_view bindingId, insys::ActionMap*& map,
                         insys::Binding*& binding, std::string* error) {
        if (!actions_) {
            *error = "input action asset is empty";
            return false;
        }
        const insys::Guid id = insys::Guid::parse(bindingId);
        if (!id.valid()) {
            *error = "invalid binding id";
            return false;
        }
        for (insys::ActionMap& candidateMap : actions_->maps) {
            for (insys::Binding& candidate : candidateMap.bindings) {
                if (candidate.id == id) {
                    map = &candidateMap;
                    binding = &candidate;
                    return true;
                }
            }
        }
        *error = "input binding not found";
        return false;
    }

    bool resetBinding(std::string_view action, std::string_view bindingId, std::string* error) {
        std::string ignoredError;
        if (error == nullptr) {
            error = &ignoredError;
        }
        (void)action;
        insys::ActionMap* map = nullptr;
        insys::Binding* binding = nullptr;
        if (!findBindingById(bindingId, map, binding, error)) {
            return false;
        }
        (void)map;
        binding->overridePath.clear();
        binding->overrideProcessors.clear();
        binding->overrideInteractions.clear();
        if (actions_->state() != nullptr) {
            (void)actions_->re_resolve();
        }
        return true;
    }

    bool resetAllBindings(std::string* error) {
        (void)error;
        if (!actions_) {
            return false;
        }
        for (insys::ActionMap& map : actions_->maps) {
            for (insys::Binding& binding : map.bindings) {
                binding.overridePath.clear();
                binding.overrideProcessors.clear();
                binding.overrideInteractions.clear();
            }
        }
        if (actions_->state() != nullptr) {
            (void)actions_->re_resolve();
        }
        return true;
    }

    bool effectiveOverridesPath(std::filesystem::path& path, std::string* error) const {
        if (!bindingOverridesPath_.empty()) {
            path = bindingOverridesPath_;
            return true;
        }
        const hbn::Result<std::string> directory = hbn::platform::userDataDirectory("hobi_new");
        if (!directory) {
            *error = "cannot resolve user data directory: " + directory.error();
            return false;
        }
        path = std::filesystem::path(directory.value()) / "input" / "bindings.json";
        return true;
    }

    bool saveBindingOverrides(std::string* error) {
        std::string ignoredError;
        if (error == nullptr) {
            error = &ignoredError;
        }
        if (!initialized_ || actions_ == nullptr) {
            *error = "input service is not initialized";
            return false;
        }
        std::filesystem::path path;
        if (!effectiveOverridesPath(path, error)) {
            return false;
        }
        try {
            const std::string json = insys::save_binding_overrides(*actions_);
            return writeTextAtomically(path, json, error);
        } catch (const std::exception& exception) {
            *error = exception.what();
            return false;
        }
    }

    bool loadBindingOverrides(std::string* error) {
        std::string ignoredError;
        if (error == nullptr) {
            error = &ignoredError;
        }
        if (!initialized_ || actions_ == nullptr) {
            *error = "input service is not initialized";
            return false;
        }
        std::filesystem::path path;
        if (!effectiveOverridesPath(path, error)) {
            return false;
        }
        std::ifstream stream(path, std::ios::binary);
        if (!stream) {
            *error = "cannot open binding overrides: " + path.string();
            return false;
        }
        std::ostringstream buffer;
        buffer << stream.rdbuf();
        try {
            std::vector<std::string> warnings;
            insys::load_binding_overrides(*actions_, buffer.str(), &warnings);
            for (const std::string& warning : warnings) {
                HBN_LOG_WARN("input") << warning;
            }
            return true;
        } catch (const std::exception& exception) {
            *error = exception.what();
            return false;
        }
    }

    insys::backend::Runtime runtime_;
    insys::Settings settings_;
    std::unique_ptr<insys::System> system_;
    insys::backend::GlfwBackend backend_;
#if defined(_WIN32)
    std::unique_ptr<insys::backend::XInputBackend> xinputBackend_;
#endif
    std::unique_ptr<insys::ActionAsset> actions_;
    std::unique_ptr<insys::RebindingOperation> rebind_;
    InputRebindResult rebindResult_;
    std::string bindingOverridesPath_;
    PlayerLookup primary_;
    std::vector<ExtraPlayer> extraPlayers_;
    std::vector<insys::Gamepad*> gamepadDevices_;
    std::vector<InputGamepadState> rawGamepads_;
    std::vector<InputGamepadState> injectedGamepads_;
    std::vector<std::uint8_t> injectedGamepadDirty_;
    std::uint32_t playerCount_ = 0;
    std::unique_ptr<insys::EventTrace> trace_;
    std::vector<InputInjection> queuedInjections_;
    std::unordered_set<std::string> injectionWarnedUnknown_;
    insys::ActionDef* move_ = nullptr;
    insys::ActionDef* jump_ = nullptr;
    insys::ActionDef* fire_ = nullptr;
    insys::Keyboard* keyboard_ = nullptr;
    InputMouseState rawMouse_;
    std::array<InputActionEvent, kMaxInputActionEvents> eventStorage_{};
    std::size_t eventCount_ = 0;
    bool eventOverflowWarned_ = false;
    std::array<std::uint8_t, static_cast<std::size_t>(InputKey::Count)> keyDown_{};
    std::array<std::uint8_t, static_cast<std::size_t>(InputKey::Count)> keyPressed_{};
    std::array<std::uint8_t, static_cast<std::size_t>(InputKey::Count)> keyReleased_{};
    bool keyboardAvailable_ = false;
    std::array<std::uint8_t, (insys::kKeyCount + 7) / 8> keyBits_{};
    std::vector<char32_t> pendingText_;
    bool injectedDirty_ = false;
    InputMouseState injectedMouse_{};
    bool injectedMouseDirty_ = false;
    bool initialized_ = false;
    int deviceChangeListenerId_ = 0;
    bool deviceStateDirty_ = false;
    bool lastFocused_ = false;
    bool uiPointerCapture_ = false;
    bool uiKeyboardCapture_ = false;
    bool uiTextCapture_ = false;
    std::uint64_t frame_ = 0;
};

#else

struct InputService::Impl {
    bool initialize(const InputConfig& config, void* nativeWindow, std::string* error) {
        (void)config;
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
    bool injectMouseState(const InputMouseState& state) {
        (void)state;
        return false;
    }
    bool injectGamepadState(const InputGamepadState& state, std::uint32_t player) {
        (void)state;
        (void)player;
        return false;
    }
    bool startRebind(const InputRebindRequest& request, std::string* error) {
        (void)request;
        (void)error;
        return false;
    }
    InputRebindResult pollRebind() { return {}; }
    void cancelRebind() {}
    bool resetBinding(std::string_view action, std::string_view bindingId, std::string* error) {
        (void)action;
        (void)bindingId;
        (void)error;
        return false;
    }
    bool resetAllBindings(std::string* error) {
        (void)error;
        return false;
    }
    bool saveBindingOverrides(std::string* error) {
        (void)error;
        return false;
    }
    bool loadBindingOverrides(std::string* error) {
        (void)error;
        return false;
    }
    InputSnapshot snapshot() const { return InputSnapshot{}; }
    InputUiFrame uiFrame() { return InputUiFrame{}; }
    InputActionHandle findAction(std::string_view actionName, std::uint32_t player) const {
        (void)actionName;
        (void)player;
        return {};
    }
    InputActionState action(InputActionHandle handle) const {
        (void)handle;
        return {};
    }
    std::vector<InputActionInfo> actions() const { return {}; }
    std::vector<InputBindingInfo> bindings(std::string_view actionName) const {
        (void)actionName;
        return {};
    }
    bool setActionMapEnabled(std::string_view mapName, bool enabled, std::uint32_t player) {
        (void)mapName;
        (void)enabled;
        (void)player;
        return false;
    }
    bool switchActionMap(std::string_view mapName, std::uint32_t player) {
        (void)mapName;
        (void)player;
        return false;
    }
    std::string currentActionMap(std::uint32_t player) const {
        (void)player;
        return {};
    }
    bool setControlScheme(std::string_view schemeName, std::uint32_t player) {
        (void)schemeName;
        (void)player;
        return false;
    }
    void queueInjection(const InputInjection& injection) { (void)injection; }
    void queueInjection(std::span<const InputInjection> injections) { (void)injections; }
    bool startInputTrace(std::string* error) {
        if (error != nullptr) {
            *error = "insys input backend is unavailable";
        }
        return false;
    }
    void stopInputTrace() {}
    bool saveInputTrace(std::string_view path, std::string* error) const {
        (void)path;
        if (error != nullptr) {
            *error = "input trace is not available";
        }
        return false;
    }
    bool loadInputTrace(std::string_view path, std::string* error) {
        (void)path;
        if (error != nullptr) {
            *error = "insys input backend is unavailable";
        }
        return false;
    }
    bool replayInputTrace(double speed, std::string* error) {
        (void)speed;
        if (error != nullptr) {
            *error = "input trace is not loaded";
        }
        return false;
    }
    InputTraceInfo inputTraceInfo() const { return {}; }
    InputMouseState mouse(std::uint32_t player) const {
        (void)player;
        return {};
    }
    InputKeyboardState keyboard(std::uint32_t player) const {
        (void)player;
        return {};
    }
    InputGamepadState gamepad(std::uint32_t player) const {
        (void)player;
        return {};
    }
    bool keyDown(InputKey key) const {
        (void)key;
        return false;
    }
    bool keyPressed(InputKey key) const {
        (void)key;
        return false;
    }
    bool keyReleased(InputKey key) const {
        (void)key;
        return false;
    }
    bool gamepadButtonDown(InputGamepadButton button, std::uint32_t player) const {
        (void)button;
        (void)player;
        return false;
    }
    float gamepadAxis(InputGamepadAxis axis, std::uint32_t player) const {
        (void)axis;
        (void)player;
        return 0.0f;
    }
    bool focused() const { return false; }
    std::span<const InputActionEvent> events() const { return {}; }
    void setUiCapture(bool pointer, bool keyboard, bool text) {
        (void)pointer;
        (void)keyboard;
        (void)text;
    }

    std::uint32_t localPlayerCount() const { return 0; }

    bool initialized_ = false;
    bool uiPointerCapture_ = false;
    bool uiKeyboardCapture_ = false;
    bool uiTextCapture_ = false;
};

#endif

InputService::InputService() : impl_(std::make_unique<Impl>()) {}

InputService::~InputService() { shutdown(); }

bool InputService::initialize(void* nativeWindow, std::string* error) {
    return initialize(InputConfig{}, nativeWindow, error);
}

void InputService::shutdown() { impl_->shutdown(); }

bool InputService::initialized() const noexcept { return impl_->initialized_; }

void InputService::update(double deltaTime) { impl_->update(deltaTime); }

InputSnapshot InputService::snapshot() const { return impl_->snapshot(); }

InputUiFrame InputService::uiFrame() { return impl_->uiFrame(); }

bool InputService::injectKey(char key, bool down) { return impl_->injectKey(key, down); }

bool InputService::injectMouseState(const InputMouseState& state) {
    return impl_->injectMouseState(state);
}

bool InputService::injectGamepadState(const InputGamepadState& state, std::uint32_t player) {
    return impl_->injectGamepadState(state, player);
}

void InputService::setUiCapture(bool pointer, bool keyboard, bool text) {
    impl_->setUiCapture(pointer, keyboard, text);
}

bool InputService::uiCapturesPointer() const noexcept { return impl_->uiPointerCapture_; }

bool InputService::uiCapturesKeyboard() const noexcept { return impl_->uiKeyboardCapture_; }

bool InputService::uiCapturesText() const noexcept { return impl_->uiTextCapture_; }

bool InputService::initialize(const InputConfig& config, void* nativeWindow, std::string* error) {
    shutdown();
    return impl_->initialize(config, nativeWindow, error);
}

InputActionHandle InputService::findAction(std::string_view actionName,
                                           std::uint32_t player) const {
    return impl_->findAction(actionName, player);
}

InputActionState InputService::action(std::string_view actionName, std::uint32_t player) const {
    return impl_->action(impl_->findAction(actionName, player));
}

InputActionState InputService::action(InputActionHandle handle) const {
    return impl_->action(handle);
}

float InputService::axis1D(std::string_view actionName, std::uint32_t player) const {
    return action(actionName, player).value;
}

InputVector2 InputService::axis2D(std::string_view actionName, std::uint32_t player) const {
    return action(actionName, player).axis;
}

bool InputService::button(std::string_view actionName, std::uint32_t player) const {
    return action(actionName, player).held;
}

bool InputService::buttonPressed(std::string_view actionName, std::uint32_t player) const {
    return action(actionName, player).pressed;
}

bool InputService::buttonReleased(std::string_view actionName, std::uint32_t player) const {
    return action(actionName, player).released;
}

std::vector<InputActionInfo> InputService::actions() const { return impl_->actions(); }

std::vector<InputBindingInfo> InputService::bindings(std::string_view actionName) const {
    return impl_->bindings(actionName);
}

InputMouseState InputService::mouse(std::uint32_t player) const { return impl_->mouse(player); }

InputKeyboardState InputService::keyboard(std::uint32_t player) const {
    return impl_->keyboard(player);
}

InputGamepadState InputService::gamepad(std::uint32_t player) const {
    return impl_->gamepad(player);
}

bool InputService::keyDown(InputKey key) const { return impl_->keyDown(key); }

bool InputService::keyPressed(InputKey key) const { return impl_->keyPressed(key); }

bool InputService::keyReleased(InputKey key) const { return impl_->keyReleased(key); }

bool InputService::gamepadButtonDown(InputGamepadButton button, std::uint32_t player) const {
    return impl_->gamepadButtonDown(button, player);
}

float InputService::gamepadAxis(InputGamepadAxis axis, std::uint32_t player) const {
    return impl_->gamepadAxis(axis, player);
}

std::span<const InputActionEvent> InputService::events() const { return impl_->events(); }

bool InputService::setActionMapEnabled(std::string_view mapName, bool enabled,
                                       std::uint32_t player) {
    return impl_->setActionMapEnabled(mapName, enabled, player);
}

bool InputService::switchActionMap(std::string_view mapName, std::uint32_t player) {
    return impl_->switchActionMap(mapName, player);
}

std::string InputService::currentActionMap(std::uint32_t player) const {
    return impl_->currentActionMap(player);
}

bool InputService::setControlScheme(std::string_view schemeName, std::uint32_t player) {
    return impl_->setControlScheme(schemeName, player);
}

std::uint32_t InputService::localPlayerCount() const { return impl_->localPlayerCount(); }

bool InputService::startRebind(const InputRebindRequest& request, std::string* error) {
    return impl_->startRebind(request, error);
}

InputRebindResult InputService::pollRebind() { return impl_->pollRebind(); }

void InputService::cancelRebind() { impl_->cancelRebind(); }

bool InputService::resetBinding(std::string_view action, std::string_view bindingId,
                                std::string* error) {
    return impl_->resetBinding(action, bindingId, error);
}

bool InputService::resetAllBindings(std::string* error) { return impl_->resetAllBindings(error); }

bool InputService::saveBindingOverrides(std::string* error) {
    return impl_->saveBindingOverrides(error);
}

bool InputService::loadBindingOverrides(std::string* error) {
    return impl_->loadBindingOverrides(error);
}

void InputService::queueInjection(const InputInjection& injection) {
    impl_->queueInjection(injection);
}

void InputService::queueInjection(std::span<const InputInjection> injections) {
    impl_->queueInjection(injections);
}

bool InputService::startInputTrace(std::string* error) { return impl_->startInputTrace(error); }

void InputService::stopInputTrace() { impl_->stopInputTrace(); }

bool InputService::saveInputTrace(std::string_view path, std::string* error) const {
    return impl_->saveInputTrace(path, error);
}

bool InputService::loadInputTrace(std::string_view path, std::string* error) {
    return impl_->loadInputTrace(path, error);
}

bool InputService::replayInputTrace(double speed, std::string* error) {
    return impl_->replayInputTrace(speed, error);
}

InputTraceInfo InputService::inputTraceInfo() const { return impl_->inputTraceInfo(); }

bool InputService::focused() const { return impl_->focused(); }

} // namespace hbn
