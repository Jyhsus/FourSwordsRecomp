// fs_activity_test.cpp — the device indicators of the Local play page
// (src/fs_activity.h), driven with SDL virtual controllers and pushed key
// events. Real controller drivers are switched off. No ROM, no window.
//
//   ctest --test-dir build -R fs_activity

#define SDL_MAIN_HANDLED   // a plain console program; no SDL_main
#include <SDL.h>

#include <array>
#include <cstdio>

#include "fs_activity.h"

namespace {

int failures = 0;

void check(bool ok, const char* what, int line) {
    if (ok) return;
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

struct Virtual {
    int instance = -1;
    SDL_Joystick* handle = nullptr;           // to move it
    SDL_GameController* controller = nullptr;  // as the launcher opens it
};

Virtual attach() {
    SDL_VirtualJoystickDesc desc{};
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    desc.naxes = SDL_CONTROLLER_AXIS_MAX;
    desc.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
    const int device = SDL_JoystickAttachVirtualEx(&desc);
    Virtual pad;
    if (device < 0) {
        std::fprintf(stderr, "attach failed: %s\n", SDL_GetError());
        return pad;
    }
    SDL_PumpEvents();
    pad.instance = SDL_JoystickGetDeviceInstanceID(device);
    pad.handle = SDL_JoystickOpen(device);
    pad.controller = SDL_GameControllerOpen(device);
    return pad;
}

void update() {
    SDL_JoystickUpdate();
    SDL_PumpEvents();
}

void press(const Virtual& pad, SDL_GameControllerButton button, bool down) {
    SDL_JoystickSetVirtualButton(pad.handle, button, down ? 1 : 0);
    update();
}

void tilt(const Virtual& pad, SDL_GameControllerAxis axis, Sint16 value) {
    SDL_JoystickSetVirtualAxis(pad.handle, axis, value);
    update();
}

void key_event(SDL_Scancode code, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    event.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    event.key.keysym.scancode = code;
    SDL_PushEvent(&event);
}

constexpr Uint64 kLong = fsr::InputActivity::kShowMs + 1000;   // well past a press

void keyboard() {
    fsr::InputActivity activity;
    // As the launcher holds them; the second name binds nothing.
    const char* keys[] = {"J", "(unbound)", "Right Shift"};
    activity.watch(keys, 3);
    std::array<Uint8, SDL_NUM_SCANCODES> state{};
    CHECK(!activity.keyboard(state.data(), SDL_GetTicks64()));

    // Pressed and released between two frames: seen, then gone.
    key_event(SDL_SCANCODE_J, true);
    key_event(SDL_SCANCODE_J, false);
    const Uint64 now = SDL_GetTicks64();
    CHECK(activity.keyboard(state.data(), now));
    CHECK(!activity.keyboard(state.data(), now + kLong));

    // A key the game does not use lights nothing, tapped or held.
    {
        fsr::InputActivity fresh;   // with no press of J still showing
        fresh.watch(keys, 3);
        key_event(SDL_SCANCODE_K, true);
        state[SDL_SCANCODE_K] = 1;
        CHECK(!fresh.keyboard(state.data(), SDL_GetTicks64()));
        state[SDL_SCANCODE_K] = 0;
    }

    // Held: lit as long as it is held, off once released.
    const Uint64 held = SDL_GetTicks64() + kLong;
    state[SDL_SCANCODE_RSHIFT] = 1;
    CHECK(activity.keyboard(state.data(), held));
    CHECK(activity.keyboard(state.data(), held + 10 * kLong));
    state[SDL_SCANCODE_RSHIFT] = 0;
    CHECK(!activity.keyboard(state.data(), held + 10 * kLong + 1));

    // The keys can be rebound while the launcher runs.
    const char* rebound[] = {"K"};
    activity.watch(rebound, 1);
    state[SDL_SCANCODE_J] = 1;
    CHECK(!activity.keyboard(state.data(), held + 20 * kLong));
    state[SDL_SCANCODE_J] = 0;
    state[SDL_SCANCODE_K] = 1;
    CHECK(activity.keyboard(state.data(), held + 20 * kLong));
}

void pads() {
    Virtual a = attach(), b = attach();
    fsr::InputActivity activity;
    const char* keys[] = {"J"};
    activity.watch(keys, 1);
    update();
    const auto lit = [&](const Virtual& pad, Uint64 now) {
        return activity.pad(pad.instance, pad.controller, now);
    };
    std::array<Uint8, SDL_NUM_SCANCODES> state{};
    Uint64 now = SDL_GetTicks64();
    CHECK(!lit(a, now) && !lit(b, now));

    // A tap between two frames lights that controller only, and not the keyboard.
    press(a, SDL_CONTROLLER_BUTTON_A, true);
    press(a, SDL_CONTROLLER_BUTTON_A, false);
    now = SDL_GetTicks64();
    CHECK(lit(a, now) && !lit(b, now));
    CHECK(!activity.keyboard(state.data(), now));
    CHECK(!lit(a, now + kLong));

    // A key lights no controller.
    key_event(SDL_SCANCODE_J, true);
    now = SDL_GetTicks64() + kLong;
    CHECK(!lit(a, now) && !lit(b, now));

    // Both players at once: each its own, for as long as it is held.
    press(a, SDL_CONTROLLER_BUTTON_BACK, true);
    state[SDL_SCANCODE_J] = 1;
    now += kLong;
    CHECK(lit(a, now) && !lit(b, now) && activity.keyboard(state.data(), now));
    CHECK(lit(a, now + 10 * kLong) && activity.keyboard(state.data(), now + 10 * kLong));
    press(a, SDL_CONTROLLER_BUTTON_BACK, false);
    now += 20 * kLong;
    CHECK(!lit(a, now) && activity.keyboard(state.data(), now));
    state[SDL_SCANCODE_J] = 0;

    // A button the game does not read.
    press(b, SDL_CONTROLLER_BUTTON_Y, true);
    CHECK(!lit(b, SDL_GetTicks64()));
    press(b, SDL_CONTROLLER_BUTTON_Y, false);

    // A stick at rest wanders; only past the game's dead zone is it input.
    now += kLong;
    for (const Sint16 rest : {Sint16(400), Sint16(-6000), Sint16(15000), Sint16(-15000)}) {
        tilt(b, SDL_CONTROLLER_AXIS_LEFTX, rest);
        tilt(b, SDL_CONTROLLER_AXIS_LEFTY, rest);
        CHECK(!lit(b, now));
    }
    tilt(b, SDL_CONTROLLER_AXIS_RIGHTX, 32000);   // the game does not read it
    CHECK(!lit(b, now));
    tilt(b, SDL_CONTROLLER_AXIS_LEFTY, -30000);
    CHECK(lit(b, now) && !lit(a, now));
    CHECK(lit(b, now + 10 * kLong));
    // A flick shows for the minimum time, then goes out.
    tilt(b, SDL_CONTROLLER_AXIS_LEFTY, 0);
    CHECK(!lit(b, now + 10 * kLong + 1));
    now += 20 * kLong;
    tilt(b, SDL_CONTROLLER_AXIS_LEFTY, 30000);
    CHECK(lit(b, now));
    tilt(b, SDL_CONTROLLER_AXIS_LEFTY, 0);
    CHECK(lit(b, now + fsr::InputActivity::kShowMs - 1));
    CHECK(!lit(b, now + fsr::InputActivity::kShowMs));

    SDL_GameControllerClose(a.controller);
    SDL_GameControllerClose(b.controller);
    SDL_JoystickClose(a.handle);
    SDL_JoystickClose(b.handle);
}

}  // namespace

int main(int, char**) {
    SDL_SetMainReady();
    // Only virtual controllers, heard without a window.
    for (const char* hint : {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_RAWINPUT,
                             SDL_HINT_DIRECTINPUT_ENABLED, SDL_HINT_JOYSTICK_WGI}) {
        SDL_SetHint(hint, "0");
    }
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_PumpEvents();
    if (SDL_NumJoysticks() != 0) {
        std::fprintf(stderr, "a real controller is still visible; the test needs none\n");
        SDL_Quit();
        return 1;
    }
    keyboard();
    pads();
    SDL_Quit();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("fs_activity: ok\n");
    return 0;
}
