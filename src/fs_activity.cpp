#include "fs_activity.h"

#include <algorithm>

#include "fs_pad_map.h"
#include "fs_pads.h"

namespace fsr {

bool InputActivity::Light::lit(bool down, Uint64 now) {
    // A press no event announced, such as a stick pushed.
    if (down && !held) until = std::max(until, now + kShowMs);
    held = down;
    return down || now < until;
}

InputActivity::~InputActivity() {
    if (watching_) SDL_DelEventWatch(&InputActivity::on_event, this);
}

void InputActivity::watch(const char* const* keys, int count) {
    {
        const std::lock_guard<std::mutex> hold(lock_);
        keys_.clear();
        for (int i = 0; i < count; ++i) {
            const SDL_Scancode code =
                keys[i] && *keys[i] ? SDL_GetScancodeFromName(keys[i]) : SDL_SCANCODE_UNKNOWN;
            if (code != SDL_SCANCODE_UNKNOWN) keys_.push_back(code);
        }
    }
    if (!watching_) {
        SDL_AddEventWatch(&InputActivity::on_event, this);
        watching_ = true;
    }
}

bool InputActivity::keyboard(const Uint8* state, Uint64 now) {
    const std::lock_guard<std::mutex> hold(lock_);
    bool down = false;
    for (const SDL_Scancode code : keys_) down |= state[code] != 0;
    return keyboard_.lit(down, now);
}

bool InputActivity::pad(int instance, SDL_GameController* controller, Uint64 now) {
    const std::uint16_t buttons = controller ? pad_buttons(controller) : 0;
    const std::lock_guard<std::mutex> hold(lock_);
    return pads_[instance].lit(buttons != 0, now);
}

int InputActivity::on_event(void* self, SDL_Event* event) {
    static_cast<InputActivity*>(self)->seen(*event);
    return 0;   // ignored by SDL for a watcher
}

void InputActivity::seen(const SDL_Event& event) {
    if (event.type == SDL_KEYDOWN && !event.key.repeat) {
        const std::lock_guard<std::mutex> hold(lock_);
        if (std::find(keys_.begin(), keys_.end(), event.key.keysym.scancode) != keys_.end()) {
            keyboard_.until = SDL_GetTicks64() + kShowMs;
        }
    } else if (event.type == SDL_CONTROLLERBUTTONDOWN) {
        for (const SDL_GameControllerButton button : kPadMap) {
            if (event.cbutton.button != button) continue;
            const std::lock_guard<std::mutex> hold(lock_);
            pads_[event.cbutton.which].until = SDL_GetTicks64() + kShowMs;
            break;
        }
    }
}

}  // namespace fsr
