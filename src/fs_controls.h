#pragma once
// fs_controls.h — the pictures of the launcher's Controls page and its button
// hints (docs/DESIGN.md section 12). Drawn with Dear ImGui's draw lists: no
// image assets. Two devices are kept apart: the one the player is navigating
// with (the hints) and the one chosen on Controls (the map).

#include "imgui.h"
#include "launcher_theme.h"

namespace fsr::controls {

enum class Device { Keyboard, Xbox, Switch, PlayStation };

// The ten GBA inputs in the launcher's binding order: Up, Down, Left, Right, A,
// B, L, R, Start, Select.
constexpr int kInputs = 10;

// A pad's family from SDL's controller type; unknown pads are shown as Xbox.
Device family_of(int sdl_controller_type);

// `current`, or the device that gave this frame's input: a key or a click is the
// keyboard, a button or stick of an open controller its family. Call inside a
// frame.
Device navigating(Device current);

// The name of a GBA control, and of the key a binding names ("Right Shift" in
// keybinds.ini; the keycap of the player's own layout) in the launcher's
// language.
const char* control_name(int input);
const char* key_text(const char* binding, char* buffer, int size);

// The hints Move, Confirm, Back and Tabs with `device`'s buttons, in one line
// ending at `right_middle`. `back_word` names what the back button does there if
// not "Back"; without `tabs` that hint is left out, and `tabs_word` renames it
// (the pause menu's categories).
void draw_hints(const LauncherTheme& th, ImFont* small, Device device, ImVec2 right_middle,
                const char* back_word = nullptr, bool tabs = true,
                const char* tabs_word = nullptr);

// What the left middle button of that kind of pad is called: SDL's Back, which
// the launcher gives no use, so holding it says whose a pad is.
const char* identify_button(int sdl_controller_type);

// The height keyboard_map() takes in `width`, no taller than `max_height`.
float keyboard_height(float width, float max_height);

// A keyboard at `at`, each key with its own inscription only. The keys that
// `bindings` use are tinted; the one of the input in focus (or -1) is filled and
// the one of the input being captured (or -1) outlined. False when neither is on
// the picture.
bool keyboard_map(const LauncherTheme& th, ImFont* small, const char* const (&bindings)[kInputs],
                  int focused, int capturing, ImVec2 at, float width, float height);

// The controller of `device`'s family with what each button does in the game
// (fs_pad_map.h). Takes the width available.
void pad_map(const LauncherTheme& th, ImFont* small, ImFont* strong, Device device);

}  // namespace fsr::controls
