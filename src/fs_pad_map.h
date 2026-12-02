#pragma once
// fs_pad_map.h — which controller button presses each GBA button. Fixed: the
// game has no controller rebinding. The one table local play reads (fs_pads.cpp)
// and the launcher's Controls map draws (fs_controls.cpp).

#include <SDL_gamecontroller.h>

namespace fsr {

// In GBA KEYINPUT bit order: A, B, Select, Start, Right, Left, Up, Down, R, L.
// Local play also reads the left stick as the Control Pad.
inline constexpr SDL_GameControllerButton kPadMap[10] = {
    SDL_CONTROLLER_BUTTON_A,           SDL_CONTROLLER_BUTTON_B,
    SDL_CONTROLLER_BUTTON_BACK,        SDL_CONTROLLER_BUTTON_START,
    SDL_CONTROLLER_BUTTON_DPAD_RIGHT,  SDL_CONTROLLER_BUTTON_DPAD_LEFT,
    SDL_CONTROLLER_BUTTON_DPAD_UP,     SDL_CONTROLLER_BUTTON_DPAD_DOWN,
    SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_LEFTSHOULDER};

}  // namespace fsr
