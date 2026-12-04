#include <hbn/input/input.hpp>
#include <hbn/platform/platform.hpp>

#include <cmath>
#include <cstdio>

namespace {
constexpr int kUnavailable = 77;

bool near(float value, float expected) { return std::fabs(value - expected) < 0.01f; }
} // namespace

int main() {
    hbn::platform::PlatformConfig config;
    config.window.width = 320;
    config.window.height = 180;
    config.window.title = "hobi_new input smoke";
    config.window.visible = false;

    hbn::platform::Platform platform;
    const hbn::Result<void> initialized = platform.initialize(config);
    if (!initialized) {
        std::fprintf(stderr, "input smoke: platform unavailable: %s\n",
                     initialized.error().c_str());
        return kUnavailable;
    }

    hbn::platform::IWindow* window = platform.services().window;
    if (window == nullptr) {
        std::fprintf(stderr, "input smoke: window unavailable\n");
        return kUnavailable;
    }

    hbn::InputService input;
    std::string error;
    if (!input.initialize(window->inputHandle(), &error)) {
        std::fprintf(stderr, "input smoke: input unavailable: %s\n", error.c_str());
        return kUnavailable;
    }

    input.update(0.0);
    if (!input.snapshot().available) {
        std::fprintf(stderr, "input smoke: snapshot unavailable\n");
        return 1;
    }
    if (!input.mouse().available || !input.keyboard().available) {
        std::fprintf(stderr, "input smoke: raw devices unavailable\n");
        return 1;
    }

    if (!input.injectKey('w', true) || !input.injectKey('d', true)) {
        std::fprintf(stderr, "input smoke: key injection unavailable\n");
        return 1;
    }
    input.update(1.0 / 60.0);
    hbn::InputSnapshot snapshot = input.snapshot();
    if (!near(snapshot.move.x, 0.70710678f) || !near(snapshot.move.y, 0.70710678f)) {
        std::fprintf(stderr, "input smoke: diagonal move mismatch (%.3f, %.3f)\n", snapshot.move.x,
                     snapshot.move.y);
        return 1;
    }
    if (!input.keyDown(hbn::InputKey::W) || !input.keyDown(hbn::InputKey::D) ||
        !input.keyPressed(hbn::InputKey::W)) {
        std::fprintf(stderr, "input smoke: raw keyboard press mismatch\n");
        return 1;
    }

    const hbn::InputUiFrame ui = input.uiFrame();
    if (!ui.available || !ui.keys[0x57] || !ui.keys[0x44]) {
        std::fprintf(stderr, "input smoke: UI keyboard frame missing W/D\n");
        return 1;
    }

    input.setUiCapture(false, true, false);
    snapshot = input.snapshot();
    if (!input.uiCapturesKeyboard() || !near(snapshot.move.x, 0.0f) ||
        !near(snapshot.move.y, 0.0f)) {
        std::fprintf(stderr, "input smoke: UI keyboard capture did not mask movement\n");
        return 1;
    }
    input.setUiCapture(false, false, false);

    input.injectKey('w', false);
    input.update(1.0 / 60.0);
    snapshot = input.snapshot();
    if (!near(snapshot.move.x, 1.0f) || !near(snapshot.move.y, 0.0f)) {
        std::fprintf(stderr, "input smoke: horizontal move mismatch (%.3f, %.3f)\n",
                     snapshot.move.x, snapshot.move.y);
        return 1;
    }
    if (input.keyDown(hbn::InputKey::W) || !input.keyReleased(hbn::InputKey::W)) {
        std::fprintf(stderr, "input smoke: raw keyboard release mismatch\n");
        return 1;
    }

    input.injectKey('d', false);
    input.injectKey(' ', true);
    input.update(1.0 / 60.0);
    snapshot = input.snapshot();
    if (!snapshot.jumpPressed || !snapshot.jumpHeld) {
        std::fprintf(stderr, "input smoke: jump press not observed\n");
        return 1;
    }

    input.injectKey(' ', false);
    input.update(1.0 / 60.0);
    snapshot = input.snapshot();
    if (!snapshot.jumpReleased || snapshot.jumpHeld) {
        std::fprintf(stderr, "input smoke: jump release not observed\n");
        return 1;
    }

    hbn::InputMouseState mouse = input.mouse();
    mouse.down[static_cast<std::size_t>(hbn::InputMouseButton::Left)] = true;
    if (!input.injectMouseState(mouse)) {
        std::fprintf(stderr, "input smoke: mouse injection unavailable\n");
        return 1;
    }
    input.update(1.0 / 60.0);
    snapshot = input.snapshot();
    if (!snapshot.firePressed || !snapshot.fireHeld || !input.mouse().available ||
        !input.mouse().down[static_cast<std::size_t>(hbn::InputMouseButton::Left)]) {
        std::fprintf(stderr, "input smoke: fire press not observed\n");
        return 1;
    }

    mouse.down[static_cast<std::size_t>(hbn::InputMouseButton::Left)] = false;
    if (!input.injectMouseState(mouse)) {
        std::fprintf(stderr, "input smoke: mouse release injection unavailable\n");
        return 1;
    }
    input.update(1.0 / 60.0);
    snapshot = input.snapshot();
    if (!snapshot.fireReleased || snapshot.fireHeld) {
        std::fprintf(stderr, "input smoke: fire release not observed\n");
        return 1;
    }

    input.shutdown();
    platform.shutdown();
    std::puts("input smoke: ok");
    return 0;
}
