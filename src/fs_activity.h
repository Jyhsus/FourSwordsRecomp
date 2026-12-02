#pragma once
// fs_activity.h — which devices are sending the game's input right now, for the
// indicators of the Local play page. "The game's input" is what local play reads:
// the keys keybinds.ini gives the GBA's ten inputs, and a controller's buttons
// and left stick as fs_pads maps them. It only looks: navigation and the
// players' devices see the same input.

#include <SDL.h>

#include <map>
#include <mutex>
#include <vector>

namespace fsr {

class InputActivity {
public:
    // A press shows at least this long, however short.
    static constexpr Uint64 kShowMs = 200;

    InputActivity() = default;
    ~InputActivity();
    InputActivity(const InputActivity&) = delete;
    InputActivity& operator=(const InputActivity&) = delete;

    // Once a frame, before asking. `keys` are the SDL names of the game's keys as
    // they are bound now (a name SDL does not know binds nothing). The first call
    // starts watching SDL's events, which catch a press that begins and ends
    // between two frames.
    void watch(const char* const* keys, int count);

    // Whether that device's indicator is lit at `now` (SDL_GetTicks64).
    // `state` is SDL_GetKeyboardState's array.
    bool keyboard(const Uint8* state, Uint64 now);
    bool pad(int instance, SDL_GameController* controller, Uint64 now);

private:
    // Lit while held, and for kShowMs from the start of a press.
    struct Light {
        Uint64 until = 0;
        bool held = false;
        bool lit(bool down, Uint64 now);
    };

    static int on_event(void* self, SDL_Event* event);
    void seen(const SDL_Event& event);

    std::mutex lock_;   // SDL may deliver events from another thread
    bool watching_ = false;
    std::vector<SDL_Scancode> keys_;
    Light keyboard_;
    std::map<int, Light> pads_;   // by joystick instance
};

}  // namespace fsr
