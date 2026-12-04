#include <hbn/input/input.hpp>

#include <cmath>
#include <cstdio>
#include <string>

namespace {
bool near(float value, float expected) { return std::fabs(value - expected) < 0.01f; }

std::size_t buttonIndex(hbn::InputGamepadButton button) { return static_cast<std::size_t>(button); }

std::size_t axisIndex(hbn::InputGamepadAxis axis) { return static_cast<std::size_t>(axis); }
} // namespace

int main() {
    hbn::InputConfig config;
    config.enableInHeadless = true;

    hbn::InputService input;
    std::string error;
    if (!input.initialize(config, nullptr, &error)) {
        std::fprintf(stderr, "input gamepad smoke: input unavailable: %s\n", error.c_str());
        return 1;
    }

    input.update(0.0);
    if (!input.snapshot().available) {
        std::fprintf(stderr, "input gamepad smoke: snapshot unavailable\n");
        return 1;
    }

    hbn::InputGamepadState gamepad;
    gamepad.available = true;
    gamepad.axes[axisIndex(hbn::InputGamepadAxis::LeftY)] = 1.0f;
    gamepad.axes[axisIndex(hbn::InputGamepadAxis::RightTrigger)] = 1.0f;
    gamepad.down[buttonIndex(hbn::InputGamepadButton::South)] = true;
    if (!input.injectGamepadState(gamepad)) {
        std::fprintf(stderr, "input gamepad smoke: injection unavailable\n");
        return 1;
    }

    input.update(1.0 / 60.0);
    hbn::InputSnapshot snapshot = input.snapshot();
    if (!near(snapshot.move.y, 1.0f) || !near(snapshot.move.x, 0.0f)) {
        std::fprintf(stderr, "input gamepad smoke: move mismatch (%.3f, %.3f)\n", snapshot.move.x,
                     snapshot.move.y);
        return 1;
    }
    if (!snapshot.jumpPressed || !snapshot.jumpHeld || !snapshot.fireHeld) {
        std::fprintf(stderr, "input gamepad smoke: actions not observed\n");
        return 1;
    }

    const hbn::InputGamepadState raw = input.gamepad();
    if (!raw.available || !raw.down[buttonIndex(hbn::InputGamepadButton::South)] ||
        !near(raw.axes[axisIndex(hbn::InputGamepadAxis::RightTrigger)], 1.0f)) {
        std::fprintf(stderr, "input gamepad smoke: raw gamepad state mismatch\n");
        return 1;
    }

    const hbn::InputUiFrame ui = input.uiFrame();
    if (!ui.available || !ui.keys[0x26] || !ui.keys[0x0D]) {
        std::fprintf(stderr, "input gamepad smoke: UI navigation mismatch\n");
        return 1;
    }

    hbn::InputGamepadState released;
    released.available = true;
    if (!input.injectGamepadState(released)) {
        std::fprintf(stderr, "input gamepad smoke: release injection unavailable\n");
        return 1;
    }
    input.update(1.0 / 60.0);
    snapshot = input.snapshot();
    if (!snapshot.jumpReleased || snapshot.jumpHeld || !snapshot.fireReleased ||
        snapshot.fireHeld || !near(snapshot.move.y, 0.0f)) {
        std::fprintf(stderr, "input gamepad smoke: release mismatch\n");
        return 1;
    }

    input.shutdown();
    std::puts("input gamepad smoke: ok");
    return 0;
}
