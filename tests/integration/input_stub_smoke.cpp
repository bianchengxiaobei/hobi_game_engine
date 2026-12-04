#include <hbn/input/input.hpp>

#include <cstdio>
#include <string>

int main() {
    hbn::InputConfig config;
    config.enableInHeadless = true;

    hbn::InputService input;
    std::string error;
    if (input.initialize(config, nullptr, &error)) {
        std::fprintf(stderr, "input stub smoke: initialize unexpectedly succeeded\n");
        return 1;
    }
    if (error.find("insys") == std::string::npos) {
        std::fprintf(stderr, "input stub smoke: error is not actionable: %s\n", error.c_str());
        return 1;
    }
    if (input.initialized() || input.snapshot().available || input.uiFrame().available) {
        std::fprintf(stderr, "input stub smoke: unavailable state is not empty\n");
        return 1;
    }
    if (input.injectKey('w', true)) {
        std::fprintf(stderr, "input stub smoke: key injection unexpectedly succeeded\n");
        return 1;
    }
    hbn::InputMouseState mouse;
    hbn::InputGamepadState gamepad;
    if (input.injectMouseState(mouse) || input.injectGamepadState(gamepad)) {
        std::fprintf(stderr, "input stub smoke: device injection unexpectedly succeeded\n");
        return 1;
    }
    input.update(1.0 / 60.0);
    if (!input.actions().empty() || !input.bindings().empty() || !input.events().empty()) {
        std::fprintf(stderr, "input stub smoke: action data is not empty\n");
        return 1;
    }
    if (input.mouse().available || input.gamepad().available || input.focused()) {
        std::fprintf(stderr, "input stub smoke: query returned available state\n");
        return 1;
    }

    hbn::InputActionAsset asset;
    if (hbn::InputActionAsset::loadFromDefault(asset, &error)) {
        std::fprintf(stderr, "input stub smoke: default asset unexpectedly loaded\n");
        return 1;
    }
    if (error.find("insys") == std::string::npos) {
        std::fprintf(stderr, "input stub smoke: asset error is not actionable: %s\n",
                     error.c_str());
        return 1;
    }

    std::puts("input stub smoke: ok");
    return 0;
}
