#include "fs_controls.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "fs_pad_map.h"
#include "fs_ui_prefs.h"

namespace fsr::controls {
namespace {

using ui::tr;

ImU32 u32(const LngColor& c, float alpha = 1.0f) {
    return ImGui::GetColorU32(ImVec4(c.r, c.g, c.b, c.a * alpha));
}

enum class Arrow { Up, Down, Left, Right };

void triangle(ImDrawList* d, ImVec2 c, float r, Arrow way, ImU32 colour) {
    const float s = r * 0.85f;
    switch (way) {
        case Arrow::Up:
            d->AddTriangleFilled({c.x, c.y - r}, {c.x + s, c.y + s * 0.7f},
                                 {c.x - s, c.y + s * 0.7f}, colour);
            break;
        case Arrow::Down:
            d->AddTriangleFilled({c.x, c.y + r}, {c.x - s, c.y - s * 0.7f},
                                 {c.x + s, c.y - s * 0.7f}, colour);
            break;
        case Arrow::Left:
            d->AddTriangleFilled({c.x - r, c.y}, {c.x + s * 0.7f, c.y - s},
                                 {c.x + s * 0.7f, c.y + s}, colour);
            break;
        case Arrow::Right:
            d->AddTriangleFilled({c.x + r, c.y}, {c.x - s * 0.7f, c.y + s},
                                 {c.x - s * 0.7f, c.y - s}, colour);
            break;
    }
}

float width_of(ImFont* font, const char* s) {
    return font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, s).x;
}

void text_at(ImDrawList* d, ImFont* font, ImVec2 at, ImU32 colour, const char* s) {
    d->AddText(font, font->FontSize, at, colour, s);
}

void centred(ImDrawList* d, ImFont* font, ImVec2 c, ImU32 colour, const char* s) {
    const ImVec2 e = font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, s);
    text_at(d, font, {c.x - e.x * 0.5f, c.y - e.y * 0.5f}, colour, s);
}

// The four symbols of a PlayStation pad's face buttons.
enum class Symbol { Cross, Circle, Square, Triangle };

void symbol(ImDrawList* d, ImVec2 c, float r, Symbol which, ImU32 colour) {
    constexpr float kLine = 1.8f;
    switch (which) {
        case Symbol::Cross:
            d->AddLine({c.x - r, c.y - r}, {c.x + r, c.y + r}, colour, kLine);
            d->AddLine({c.x - r, c.y + r}, {c.x + r, c.y - r}, colour, kLine);
            break;
        case Symbol::Circle: d->AddCircle(c, r * 1.15f, colour, 0, kLine); break;
        case Symbol::Square:
            d->AddRect({c.x - r, c.y - r}, {c.x + r, c.y + r}, colour, 0.0f, 0, kLine);
            break;
        case Symbol::Triangle:
            d->AddTriangle({c.x, c.y - r * 1.2f}, {c.x + r * 1.15f, c.y + r * 0.85f},
                           {c.x - r * 1.15f, c.y + r * 0.85f}, colour, kLine);
            break;
    }
}

// SDL's controller buttons or stick past this much count as navigating.
constexpr int kAxisPushed = 16000;

}  // namespace

Device family_of(int type) {
    switch (type) {
        case SDL_CONTROLLER_TYPE_PS3:
        case SDL_CONTROLLER_TYPE_PS4:
        case SDL_CONTROLLER_TYPE_PS5: return Device::PlayStation;
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return Device::Switch;
        default: return Device::Xbox;
    }
}

Device navigating(Device current) {
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        SDL_GameController* pad =
            SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));
        if (!pad) continue;   // not one the launcher opened
        bool used = false;
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX && !used; ++b) {
            used = SDL_GameControllerGetButton(pad, static_cast<SDL_GameControllerButton>(b)) != 0;
        }
        for (int a = 0; a < SDL_CONTROLLER_AXIS_MAX && !used; ++a) {
            const int v = SDL_GameControllerGetAxis(pad, static_cast<SDL_GameControllerAxis>(a));
            used = v > kAxisPushed || v < -kAxisPushed;
        }
        if (used) return family_of(SDL_GameControllerGetType(pad));
    }
    const ImGuiIO& io = ImGui::GetIO();
    for (int b = 0; b < 3; ++b) {
        if (io.MouseClicked[b]) return Device::Keyboard;
    }
    for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; ++k) {
        const ImGuiKey key = static_cast<ImGuiKey>(k);
        const bool pad_or_mouse = (k >= ImGuiKey_GamepadStart && k <= ImGuiKey_GamepadRStickDown) ||
                                  (k >= ImGuiKey_MouseLeft && k <= ImGuiKey_MouseWheelY);
        if (!pad_or_mouse && ImGui::IsKeyPressed(key, false)) return Device::Keyboard;
    }
    return current;
}

const char* identify_button(int type) {
    switch (type) {
        case SDL_CONTROLLER_TYPE_XBOXONE: return tr("View", "Vista");
        case SDL_CONTROLLER_TYPE_PS3: return "Select";
        case SDL_CONTROLLER_TYPE_PS4: return "SHARE";
        case SDL_CONTROLLER_TYPE_PS5: return tr("Create", "Crear");
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return "\xE2\x80\x93";
        default: return "Back";
    }
}

const char* control_name(int input) {
    switch (input) {
        case 0: return tr("D-pad up", "Cruceta arriba");
        case 1: return tr("D-pad down", "Cruceta abajo");
        case 2: return tr("D-pad left", "Cruceta izquierda");
        case 3: return tr("D-pad right", "Cruceta derecha");
        case 4: return tr("A Button", "Bot\xC3\xB3n A");
        case 5: return tr("B Button", "Bot\xC3\xB3n B");
        case 6: return tr("L Button", "Bot\xC3\xB3n L");
        case 7: return tr("R Button", "Bot\xC3\xB3n R");
        case 8: return "Start";
        case 9: return "Select";
        default: return "";
    }
}

namespace {

// What is printed on the key at `code`.
std::string keycap(SDL_Scancode code) {
    switch (code) {
        case SDL_SCANCODE_RETURN: return tr("Enter", "Intro");
        case SDL_SCANCODE_ESCAPE: return "Esc";
        case SDL_SCANCODE_BACKSPACE: return tr("Backspace", "Retroceso");
        case SDL_SCANCODE_TAB: return "Tab";
        case SDL_SCANCODE_SPACE: return tr("Space", "Espacio");
        case SDL_SCANCODE_CAPSLOCK: return tr("Caps", "Bloq");
        case SDL_SCANCODE_LSHIFT:
        case SDL_SCANCODE_RSHIFT: return tr("Shift", "May\xC3\xBAs");
        case SDL_SCANCODE_LCTRL:
        case SDL_SCANCODE_RCTRL: return "Ctrl";
        case SDL_SCANCODE_LALT: return "Alt";
        case SDL_SCANCODE_RALT: return "Alt Gr";
        case SDL_SCANCODE_LGUI:
        case SDL_SCANCODE_RGUI: return "Win";
        case SDL_SCANCODE_APPLICATION: return tr("Menu", "Men\xC3\xBA");
        default: break;
    }
    const char* name = SDL_GetKeyName(SDL_GetKeyFromScancode(code));
    if (!name || !*name) name = SDL_GetScancodeName(code);
    return name;
}

}  // namespace

const char* key_text(const char* binding, char* buffer, int size) {
    const SDL_Scancode code =
        binding && *binding ? SDL_GetScancodeFromName(binding) : SDL_SCANCODE_UNKNOWN;
    std::string out;
    switch (code) {
        case SDL_SCANCODE_UNKNOWN: out = tr("(no key)", "(sin tecla)"); break;
        case SDL_SCANCODE_UP: out = tr("Up arrow", "Flecha arriba"); break;
        case SDL_SCANCODE_DOWN: out = tr("Down arrow", "Flecha abajo"); break;
        case SDL_SCANCODE_LEFT: out = tr("Left arrow", "Flecha izquierda"); break;
        case SDL_SCANCODE_RIGHT: out = tr("Right arrow", "Flecha derecha"); break;
        case SDL_SCANCODE_LSHIFT: out = tr("Left Shift", "May\xC3\xBAs izquierda"); break;
        case SDL_SCANCODE_RSHIFT: out = tr("Right Shift", "May\xC3\xBAs derecha"); break;
        case SDL_SCANCODE_LCTRL: out = tr("Left Ctrl", "Ctrl izquierdo"); break;
        case SDL_SCANCODE_RCTRL: out = tr("Right Ctrl", "Ctrl derecho"); break;
        default: out = keycap(code); break;
    }
    std::snprintf(buffer, static_cast<size_t>(size), "%s", out.c_str());
    return buffer;
}

void draw_hints(const LauncherTheme& th, ImFont* small, Device device, ImVec2 right_middle,
                const char* back_word, bool with_tabs, const char* tabs_word) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    // A hint is one or two button chips and a word.
    enum class Chip { Text, Round, Dpad, Arrows, Cross, Circle };
    struct Button {
        Chip chip;
        const char* label;
    };
    struct Hint {
        std::vector<Button> buttons;
        const char* word;
    };
    std::vector<Hint> hints;
    const char* move = tr("Move", "Mover");
    const char* confirm = tr("Confirm", "Confirmar");
    const char* back = back_word ? back_word : tr("Back", "Volver");
    const char* tabs = tabs_word ? tabs_word : tr("Tabs", "Pesta\xC3\xB1" "as");
    switch (device) {
        case Device::Keyboard:
            hints = {{{{Chip::Arrows, ""}}, move},
                     {{{Chip::Text, tr("Enter", "Intro")}}, confirm},
                     {{{Chip::Text, "Esc"}}, back},
                     {{{Chip::Text, "Q"}, {Chip::Text, "E"}}, tabs}};
            break;
        case Device::Xbox:
            hints = {{{{Chip::Dpad, ""}}, move},
                     {{{Chip::Round, "A"}}, confirm},
                     {{{Chip::Round, "B"}}, back},
                     {{{Chip::Text, "LB"}, {Chip::Text, "RB"}}, tabs}};
            break;
        case Device::Switch:
            // The launcher reads buttons by position: confirm is the bottom one.
            hints = {{{{Chip::Dpad, ""}}, move},
                     {{{Chip::Round, "B"}}, confirm},
                     {{{Chip::Round, "A"}}, back},
                     {{{Chip::Text, "L"}, {Chip::Text, "R"}}, tabs}};
            break;
        case Device::PlayStation:
            hints = {{{{Chip::Dpad, ""}}, move},
                     {{{Chip::Cross, ""}}, confirm},
                     {{{Chip::Circle, ""}}, back},
                     {{{Chip::Text, "L1"}, {Chip::Text, "R1"}}, tabs}};
            break;
    }
    if (!with_tabs) hints.pop_back();   // the last one on every device
    constexpr float kHeight = 24.0f, kChipGap = 4.0f, kWordGap = 7.0f, kHintGap = 18.0f;
    const auto chip_width = [&](const Button& b) {
        return b.chip == Chip::Text ? std::max(width_of(small, b.label) + 14.0f, kHeight)
                                    : kHeight;
    };
    float total = -kHintGap;
    for (const Hint& h : hints) {
        for (const Button& b : h.buttons) total += chip_width(b) + kChipGap;
        total += kWordGap - kChipGap + width_of(small, h.word) + kHintGap;
    }
    float x = right_middle.x - total;
    const float y = right_middle.y - kHeight * 0.5f;
    const ImU32 fill = u32(th.control), ink = u32(th.text);
    for (const Hint& h : hints) {
        for (const Button& b : h.buttons) {
            const float w = chip_width(b);
            const ImVec2 c(x + w * 0.5f, right_middle.y);
            if (b.chip == Chip::Text || b.chip == Chip::Arrows) {
                d->AddRectFilled({x, y}, {x + w, y + kHeight}, fill, 6.0f);
            } else if (b.chip != Chip::Dpad) {
                d->AddCircleFilled(c, kHeight * 0.5f, fill);
            }
            switch (b.chip) {
                case Chip::Text:
                case Chip::Round: centred(d, small, c, ink, b.label); break;
                case Chip::Dpad:
                    d->AddRectFilled({c.x - 4.0f, c.y - 11.0f}, {c.x + 4.0f, c.y + 11.0f}, ink, 2.0f);
                    d->AddRectFilled({c.x - 11.0f, c.y - 4.0f}, {c.x + 11.0f, c.y + 4.0f}, ink, 2.0f);
                    break;
                case Chip::Arrows:
                    triangle(d, {c.x, c.y - 7.0f}, 4.0f, Arrow::Up, ink);
                    triangle(d, {c.x, c.y + 7.0f}, 4.0f, Arrow::Down, ink);
                    triangle(d, {c.x - 7.0f, c.y}, 4.0f, Arrow::Left, ink);
                    triangle(d, {c.x + 7.0f, c.y}, 4.0f, Arrow::Right, ink);
                    break;
                case Chip::Cross: symbol(d, c, 4.5f, Symbol::Cross, ink); break;
                case Chip::Circle: symbol(d, c, 4.5f, Symbol::Circle, ink); break;
            }
            x += w + kChipGap;
        }
        x += kWordGap - kChipGap;
        text_at(d, small, {x, right_middle.y - small->FontSize * 0.5f}, u32(th.text_muted), h.word);
        x += width_of(small, h.word) + kHintGap;
    }
}

// ---- keyboard -------------------------------------------------------------------

namespace {

struct Key {
    SDL_Scancode code;
    float x, y, w;   // in key units
};

constexpr float kBoardWide = 18.35f, kBoardTall = 6.2f, kBoardPad = 12.0f, kBiggestKey = 52.0f;

const std::vector<Key>& board() {
    static const std::vector<Key> keys = [] {
        std::vector<Key> out;
        float x = 0.0f, y = 0.0f;
        const auto add = [&](SDL_Scancode code, float w) {
            out.push_back({code, x, y, w});
            x += w;
        };
        const auto row = [&](float at) { x = 0.0f; y = at; };
        add(SDL_SCANCODE_ESCAPE, 1.0f);
        x += 0.5f;
        for (int i = 0; i < 12; ++i) {
            add(static_cast<SDL_Scancode>(SDL_SCANCODE_F1 + i), 1.0f);
            if (i == 3 || i == 7) x += 0.25f;
        }
        row(1.2f);
        add(SDL_SCANCODE_GRAVE, 1.0f);
        for (int i = 0; i < 9; ++i) add(static_cast<SDL_Scancode>(SDL_SCANCODE_1 + i), 1.0f);
        add(SDL_SCANCODE_0, 1.0f);
        add(SDL_SCANCODE_MINUS, 1.0f);
        add(SDL_SCANCODE_EQUALS, 1.0f);
        add(SDL_SCANCODE_BACKSPACE, 2.0f);
        row(2.2f);
        add(SDL_SCANCODE_TAB, 1.5f);
        for (SDL_Scancode c : {SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E, SDL_SCANCODE_R,
                               SDL_SCANCODE_T, SDL_SCANCODE_Y, SDL_SCANCODE_U, SDL_SCANCODE_I,
                               SDL_SCANCODE_O, SDL_SCANCODE_P, SDL_SCANCODE_LEFTBRACKET,
                               SDL_SCANCODE_RIGHTBRACKET}) {
            add(c, 1.0f);
        }
        add(SDL_SCANCODE_BACKSLASH, 1.5f);
        row(3.2f);
        add(SDL_SCANCODE_CAPSLOCK, 1.75f);
        for (SDL_Scancode c : {SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D, SDL_SCANCODE_F,
                               SDL_SCANCODE_G, SDL_SCANCODE_H, SDL_SCANCODE_J, SDL_SCANCODE_K,
                               SDL_SCANCODE_L, SDL_SCANCODE_SEMICOLON, SDL_SCANCODE_APOSTROPHE}) {
            add(c, 1.0f);
        }
        add(SDL_SCANCODE_RETURN, 2.25f);
        row(4.2f);
        add(SDL_SCANCODE_LSHIFT, 1.25f);
        add(SDL_SCANCODE_NONUSBACKSLASH, 1.0f);
        for (SDL_Scancode c : {SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_C, SDL_SCANCODE_V,
                               SDL_SCANCODE_B, SDL_SCANCODE_N, SDL_SCANCODE_M, SDL_SCANCODE_COMMA,
                               SDL_SCANCODE_PERIOD, SDL_SCANCODE_SLASH}) {
            add(c, 1.0f);
        }
        add(SDL_SCANCODE_RSHIFT, 2.75f);
        out.push_back({SDL_SCANCODE_UP, 16.35f, y, 1.0f});   // over the Down key
        row(5.2f);
        for (SDL_Scancode c : {SDL_SCANCODE_LCTRL, SDL_SCANCODE_LGUI, SDL_SCANCODE_LALT}) {
            add(c, 1.25f);
        }
        add(SDL_SCANCODE_SPACE, 6.25f);
        for (SDL_Scancode c : {SDL_SCANCODE_RALT, SDL_SCANCODE_RGUI, SDL_SCANCODE_APPLICATION,
                               SDL_SCANCODE_RCTRL}) {
            add(c, 1.25f);
        }
        x = 15.35f;
        add(SDL_SCANCODE_LEFT, 1.0f);
        add(SDL_SCANCODE_DOWN, 1.0f);
        add(SDL_SCANCODE_RIGHT, 1.0f);
        return out;
    }();
    return keys;
}

float key_unit(float width, float max_height) {
    return std::min({(width - kBoardPad * 2.0f) / kBoardWide,
                     (max_height - kBoardPad * 2.0f) / kBoardTall, kBiggestKey});
}

}  // namespace

float keyboard_height(float width, float max_height) {
    return key_unit(width, max_height) * kBoardTall + kBoardPad * 2.0f;
}

bool keyboard_map(const LauncherTheme& th, ImFont* small, const char* const (&bindings)[kInputs],
                  int focused, int capturing, ImVec2 at, float width, float height) {
    SDL_Scancode bound[kInputs];
    for (int i = 0; i < kInputs; ++i) {
        bound[i] = bindings[i] ? SDL_GetScancodeFromName(bindings[i]) : SDL_SCANCODE_UNKNOWN;
    }
    const float unit = key_unit(width, height);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, {at.x + width, at.y + height}, u32(th.panel), th.radius_lg);
    d->AddRect(at, {at.x + width, at.y + height}, u32(th.border), th.radius_lg);
    const ImVec2 origin(at.x + (width - unit * kBoardWide) * 0.5f, at.y + kBoardPad);

    bool shown = false;
    for (const Key& key : board()) {
        const ImVec2 a(origin.x + key.x * unit + 1.5f, origin.y + key.y * unit + 1.5f);
        const ImVec2 b(a.x + key.w * unit - 3.0f, a.y + unit - 3.0f);
        bool used = false;
        for (int i = 0; i < kInputs; ++i) used |= bound[i] == key.code;
        const bool lit = focused >= 0 && bound[focused] == key.code;
        const bool listening = capturing >= 0 && bound[capturing] == key.code;
        // A key in use is tinted; the one of the assignment in focus is filled.
        d->AddRectFilled(a, b, u32(th.control), 5.0f);
        if (lit && !listening) {
            shown = true;
            d->AddRectFilled(a, b, u32(th.accent), 5.0f);
            d->AddRect({a.x - 2.5f, a.y - 2.5f}, {b.x + 2.5f, b.y + 2.5f}, u32(th.focus_ring), 7.0f,
                       0, 2.5f);
        } else if (used) {
            d->AddRectFilled(a, b, u32(th.accent, 0.38f), 5.0f);
            d->AddRect(a, b, u32(th.accent), 5.0f, 0, 1.5f);
        }
        if (listening) {
            shown = true;
            d->AddRect({a.x - 2.5f, a.y - 2.5f}, {b.x + 2.5f, b.y + 2.5f}, u32(th.warn), 7.0f, 0,
                       3.0f);
        }
        // Only what is printed on the key.
        const ImVec2 c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
        const ImU32 ink = u32(lit && !listening ? th.accent_text : used ? th.text : th.text_muted);
        if (key.code == SDL_SCANCODE_UP || key.code == SDL_SCANCODE_DOWN ||
            key.code == SDL_SCANCODE_LEFT || key.code == SDL_SCANCODE_RIGHT) {
            const Arrow way = key.code == SDL_SCANCODE_UP     ? Arrow::Up
                              : key.code == SDL_SCANCODE_DOWN ? Arrow::Down
                              : key.code == SDL_SCANCODE_LEFT ? Arrow::Left
                                                              : Arrow::Right;
            triangle(d, c, unit * 0.2f, way, ink);
            continue;
        }
        const std::string label = keycap(key.code);
        float size = std::min(small->FontSize, unit * 0.44f);
        ImVec2 e = small->CalcTextSizeA(size, FLT_MAX, 0.0f, label.c_str());
        const float room = b.x - a.x - 3.0f;
        if (e.x > room && e.x > 0.0f) {   // a long word on a narrow key
            size *= room / e.x;
            e = small->CalcTextSizeA(size, FLT_MAX, 0.0f, label.c_str());
        }
        d->AddText(small, size, {c.x - e.x * 0.5f, c.y - e.y * 0.5f}, ink, label.c_str());
    }
    return shown;
}

// ---- controllers ----------------------------------------------------------------

namespace {

// The pictures are laid out on 900 x 356 units, mirrored about x = 450.
constexpr float kPadWide = 900.0f, kPadTall = 356.0f, kMiddle = 450.0f;
constexpr float kPadTrim = 24.0f;   // empty units above the triggers, not shown

// What a physical button presses in the game, or nullptr.
const char* game_input(SDL_GameControllerButton button) {
    // The launcher's input for each bit of kPadMap (KEYINPUT order).
    static const int kInput[10] = {4, 5, 9, 8, 3, 2, 0, 1, 7, 6};
    for (int bit = 0; bit < 10; ++bit) {
        if (kPadMap[bit] == button) return control_name(kInput[bit]);
    }
    return nullptr;
}

// The right half of an outline, from the top middle down to the bottom middle:
// cubic curves, each {control 1, control 2, end}, x measured from the middle.
struct Curve {
    float ax, ay, bx, by, x, y;
};
struct Outline {
    float top;
    const Curve* right;
    int count;
};

// Each model after a front view of the pad. Xbox 360: two humps with a dip
// between them, bulging sides, and one arch from grip to grip.
constexpr Curve kXbox360Right[] = {
    {15, 85, 28, 84, 40, 82},        {62, 76, 80, 61, 113, 61},
    {136, 60, 153, 64, 164, 76},     {178, 90, 186, 116, 192, 146},
    {200, 180, 206, 215, 206, 247},  {206, 280, 204, 306, 197, 326},
    {190, 343, 181, 352, 169, 351},  {157, 351, 151, 345, 144, 337},
    {127, 313, 104, 292, 80, 284},   {55, 274, 28, 271, 0, 271}};
// Switch Pro: a nearly straight top, long grips that spread a little, and a flat
// underside between them.
constexpr Curve kSwitchProRight[] = {
    {45, 58, 88, 59, 121, 63},       {150, 67, 172, 77, 182, 94},
    {189, 108, 191, 128, 192, 147},  {197, 190, 208, 235, 208, 281},
    {209, 322, 199, 352, 174, 352},  {163, 352, 155, 343, 150, 333},
    {138, 306, 123, 272, 109, 254},  {103, 249, 96, 248, 88, 248},
    {60, 248, 30, 248, 0, 248}};
constexpr int kSeamFrom = 2, kSeamTo = 6;   // the curves between which a grip runs
constexpr Curve kDualShock4Right[] = {
    {45, 96, 62, 96, 78, 91},        {108, 82, 152, 84, 170, 103},
    {188, 123, 196, 170, 203, 224},  {214, 292, 213, 345, 186, 350},
    {159, 355, 146, 318, 130, 282},  {117, 255, 100, 243, 78, 247},
    {54, 252, 26, 252, 0, 252}};

template <int N>
constexpr Outline outline_of(float top, const Curve (&right)[N]) {
    return {top, right, N};
}
constexpr Outline kXbox360 = outline_of(85, kXbox360Right);
constexpr Outline kSwitchPro = outline_of(58, kSwitchProRight);
constexpr Outline kDualShock4 = outline_of(96, kDualShock4Right);

struct Canvas {
    ImDrawList* d;
    ImVec2 origin;
    float s;
    ImVec2 at(float x, float y) const { return {origin.x + x * s, origin.y + y * s}; }
};

// Appends segment `i` of the outline on the given side: 1 the right one, -1 the
// left one, which runs it backwards.
void segment(const Canvas& c, const Outline& o, int i, float side) {
    const Curve& k = o.right[i];
    if (side > 0.0f) {
        c.d->PathBezierCubicCurveTo(c.at(kMiddle + k.ax, k.ay), c.at(kMiddle + k.bx, k.by),
                                    c.at(kMiddle + k.x, k.y), 16);
    } else {
        const float x = i ? o.right[i - 1].x : 0.0f, y = i ? o.right[i - 1].y : o.top;
        c.d->PathBezierCubicCurveTo(c.at(kMiddle - k.bx, k.by), c.at(kMiddle - k.ax, k.ay),
                                    c.at(kMiddle - x, y), 16);
    }
}

void trace(const Canvas& c, const Outline& o) {
    c.d->PathLineTo(c.at(kMiddle, o.top));
    for (int i = 0; i < o.count; ++i) segment(c, o, i, 1.0f);
    for (int i = o.count - 1; i >= 0; --i) segment(c, o, i, -1.0f);
    c.d->_Path.pop_back();   // the start again
}

// The Switch Pro's grips are separate pieces, each from its diagonal seam.
void grip(const Canvas& c, float side, ImU32 fill, ImU32 seam) {
    const Curve& outer = kSwitchProRight[kSeamFrom];
    const Curve& inner = kSwitchProRight[kSeamTo];
    const ImVec2 a = c.at(kMiddle + side * outer.x, outer.y);
    const ImVec2 b = c.at(kMiddle + side * inner.x, inner.y);
    c.d->PathLineTo(side > 0.0f ? a : b);
    if (side > 0.0f) {
        for (int i = kSeamFrom + 1; i <= kSeamTo; ++i) segment(c, kSwitchPro, i, side);
    } else {
        for (int i = kSeamTo; i > kSeamFrom; --i) segment(c, kSwitchPro, i, side);
    }
    c.d->PathFillConcave(fill);
    c.d->AddLine(a, b, seam, 1.6f);
}

// A callout: its name and what it does beside the picture, and a line that bends
// once and ends on the button.
struct Note {
    bool on_left;
    float y;
    const char* physical;
    const char* game;
    ImVec2 bend;
    ImVec2 button;
};

}  // namespace

void pad_map(const LauncherTheme& th, ImFont* small, ImFont* strong, Device device) {
    const float width = ImGui::GetContentRegionAvail().x;
    const float s = std::min(width / kPadWide, 1.15f);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float height = (kPadTall - kPadTrim) * s;
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(at, {at.x + width, at.y + height}, u32(th.panel), th.radius_lg);
    d->AddRect(at, {at.x + width, at.y + height}, u32(th.border), th.radius_lg);
    const Canvas c{d, {at.x + (width - kPadWide * s) * 0.5f, at.y - kPadTrim * s}, s};

    const bool sony = device == Device::PlayStation;
    const bool nintendo = device == Device::Switch;
    const Outline& outline = sony ? kDualShock4 : nintendo ? kSwitchPro : kXbox360;
    const ImU32 body = u32(th.control), edge = u32(th.text_muted, 0.55f),
                part = u32(th.background), used = u32(th.accent), ink_used = u32(th.accent_text),
                ink = u32(th.text_muted);
    const auto circle = [&](float x, float y, float r, ImU32 fill) {
        d->AddCircleFilled(c.at(x, y), r * s, fill);
        d->AddCircle(c.at(x, y), r * s, edge, 0, 1.0f);
    };
    const auto box = [&](float x0, float y0, float x1, float y1, float round, ImU32 fill) {
        d->AddRectFilled(c.at(x0, y0), c.at(x1, y1), fill, round * s);
        d->AddRect(c.at(x0, y0), c.at(x1, y1), edge, round * s);
    };
    // Small print on the pad itself, never under 11 points.
    const auto print = [&](float x, float y, const char* word, ImU32 colour) {
        const float size = std::max(small->FontSize * s * 0.82f, 11.0f);
        const ImVec2 e = small->CalcTextSizeA(size, FLT_MAX, 0.0f, word);
        const ImVec2 p = c.at(x, y);
        d->AddText(small, size, {p.x - e.x * 0.5f, p.y - e.y * 0.5f}, colour, word);
    };

    // Triggers and shoulder buttons show above the body, which covers their foot.
    // Each model's have their own shape.
    for (int i = 0; i < 2; ++i) {
        const float side = i ? 1.0f : -1.0f;
        const bool lit = game_input(i ? SDL_CONTROLLER_BUTTON_RIGHTSHOULDER
                                      : SDL_CONTROLLER_BUTTON_LEFTSHOULDER) != nullptr;
        const char* trigger = sony       ? (i ? "R2" : "L2")
                              : nintendo ? (i ? "ZR" : "ZL")
                                         : (i ? "RT" : "LT");
        const char* shoulder = sony       ? (i ? "R1" : "L1")
                               : nintendo ? (i ? "R" : "L")
                                          : (i ? "RB" : "LB");
        const ImU32 on_shoulder = lit ? ink_used : ink;
        const auto at = [&](ImVec2 p) { return c.at(kMiddle + side * p.x, p.y); };
        // A shape given from its inner foot to its outer one.
        const auto shape = [&](ImVec2 from, const Curve* k, int n, ImU32 fill) {
            for (int stroke = 0; stroke < 2; ++stroke) {
                d->PathLineTo(at(from));
                for (int j = 0; j < n; ++j) {
                    d->PathBezierCubicCurveTo(at({k[j].ax, k[j].ay}), at({k[j].bx, k[j].by}),
                                              at({k[j].x, k[j].y}), 16);
                }
                if (stroke) d->PathStroke(edge, ImDrawFlags_Closed, 1.0f);
                else d->PathFillConcave(fill);
            }
        };
        if (sony) {
            const float mid = kMiddle + side * 122.0f;
            box(mid - 24, 40, mid + 24, 82, 12, part);
            print(mid, 52, trigger, ink);
            box(mid - 43, 66, mid + 43, 112, 15, lit ? used : part);
            print(mid, 77, shoulder, on_shoulder);
        } else if (nintendo) {
            // A flat slab behind a shallow bumper that follows the corner.
            box(kMiddle + side * 112 - 30, 28, kMiddle + side * 112 + 30, 62, 5, part);
            print(kMiddle + side * 112, 37, trigger, ink);
            static const Curve kBumper[3] = {{62, 50, 66, 47, 76, 47},
                                             {100, 45, 126, 46, 142, 50},
                                             {158, 56, 170, 70, 172, 98}};
            shape({58, 70}, kBumper, 3, lit ? used : part);
            print(kMiddle + side * 106, 54, shoulder, on_shoulder);
        } else {
            // A rounded trigger behind a band wrapped over the hump.
            static const Curve kTrigger[2] = {{92, 32, 98, 28, 112, 29},
                                              {130, 29, 138, 36, 140, 60}};
            shape({88, 60}, kTrigger, 2, part);
            print(kMiddle + side * 113, 36, trigger, ink);
            static const Curve kBumper[2] = {{55, 56, 82, 43, 113, 43},
                                             {146, 43, 168, 62, 173, 102}};
            shape({44, 84}, kBumper, 2, lit ? used : part);
            print(kMiddle + side * 112, 52, shoulder, on_shoulder);
        }
    }
    trace(c, outline);
    d->PathFillConcave(body);
    if (nintendo) {
        for (const float side : {-1.0f, 1.0f}) grip(c, side, u32(th.text_muted, 0.22f), edge);
    } else if (!sony) {
        // The 360's second colour runs along the arch under the pad.
        const auto at = [&](float x, float y) { return c.at(kMiddle + x, y); };
        d->PathLineTo(at(-152, 332));
        d->PathBezierCubicCurveTo(at(-132, 303), at(-108, 282), at(-82, 273), 16);
        d->PathBezierCubicCurveTo(at(-55, 263), at(-28, 260), at(0, 260), 16);
        d->PathBezierCubicCurveTo(at(28, 260), at(55, 263), at(82, 273), 16);
        d->PathBezierCubicCurveTo(at(108, 282), at(132, 303), at(152, 332), 16);
        d->PathStroke(part, 0, 9.0f * s);
    }
    trace(c, outline);
    d->PathStroke(edge, ImDrawFlags_Closed, 1.6f);

    const auto stick = [&](float x, float y, bool lit) {
        circle(x, y, 29, part);
        circle(x, y, 19, lit ? used : body);
        d->AddCircle(c.at(x, y), 12.0f * s, lit ? u32(th.accent_text, 0.45f) : edge, 0, 1.0f);
    };
    // The 360's sticks sit on mounds and have four dots on the cap.
    const auto stick_360 = [&](float x, float y, bool lit) {
        d->AddCircle(c.at(x, y), 40.0f * s, u32(th.text_muted, 0.30f), 0, 1.2f);
        circle(x, y, 32, part);
        circle(x, y, 23, lit ? used : body);
        const ImU32 dot = lit ? u32(th.accent_text, 0.6f) : edge;
        for (const ImVec2 o : {ImVec2(0, -14), ImVec2(14, 0), ImVec2(0, 14), ImVec2(-14, 0)}) {
            d->AddCircleFilled(c.at(x + o.x, y + o.y), 2.2f * s, dot);
        }
    };
    // The Switch Pro's have a wide rim around a dished centre.
    const auto stick_pro = [&](float x, float y, float well, bool lit) {
        circle(x, y, well, part);
        circle(x, y, 23, lit ? used : body);
        d->AddCircle(c.at(x, y), 15.0f * s, lit ? u32(th.accent_text, 0.55f) : edge, 0, 2.0f);
    };
    // A face button: lit when the game reads it.
    const auto face = [&](float x, float y, SDL_GameControllerButton button, const char* letter,
                          Symbol shape) {
        const bool lit = game_input(button) != nullptr;
        circle(x, y, 14.5f, lit ? used : part);
        const ImU32 mark = lit ? ink_used : ink;
        if (sony) symbol(d, c.at(x, y), 6.0f * s, shape, mark);
        else print(x, y, letter, mark);
    };
    const auto cross = [&](float x, float y, float reach, float half) {
        d->AddRectFilled(c.at(x - half, y - reach), c.at(x + half, y + reach), used, 4.0f * s);
        d->AddRectFilled(c.at(x - reach, y - half), c.at(x + reach, y + half), used, 4.0f * s);
    };

    std::vector<Note> notes;
    const char* move = tr("Move", "Mover");
    const char* pad_name = tr("D-pad", "Cruceta");
    const char* stick_name = tr("Left stick", "Stick izquierdo");
    const auto L = [] { return game_input(SDL_CONTROLLER_BUTTON_LEFTSHOULDER); };
    const auto R = [] { return game_input(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER); };
    const char* select = game_input(SDL_CONTROLLER_BUTTON_BACK);
    const char* begin = game_input(SDL_CONTROLLER_BUTTON_START);
    const char* a_input = game_input(SDL_CONTROLLER_BUTTON_A);
    const char* b_input = game_input(SDL_CONTROLLER_BUTTON_B);

    if (sony) {
        box(396, 104, 504, 176, 10, part);   // touchpad
        box(366, 101, 376, 122, 5, used);    // SHARE
        box(524, 101, 534, 122, 5, used);    // OPTIONS
        print(371, 134, "SHARE", ink);
        print(531, 134, "OPTIONS", ink);
        // The four separate arms of the D-pad, pointing at its centre.
        const float x = 321, y = 153;
        for (int i = 0; i < 4; ++i) {
            static const float kTurn[4][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};
            const float cs = kTurn[i][0], sn = kTurn[i][1];
            const auto turned = [&](float px, float py) {
                return c.at(x + px * cs - py * sn, y + px * sn + py * cs);
            };
            const ImVec2 arm[5] = {turned(-9, -31), turned(9, -31), turned(9, -16),
                                   turned(0, -6), turned(-9, -16)};
            d->AddConvexPolyFilled(arm, 5, used);
        }
        face(579, 125, SDL_CONTROLLER_BUTTON_Y, "", Symbol::Triangle);
        face(607, 153, SDL_CONTROLLER_BUTTON_B, "", Symbol::Circle);
        face(579, 181, SDL_CONTROLLER_BUTTON_A, "", Symbol::Cross);
        face(551, 153, SDL_CONTROLLER_BUTTON_X, "", Symbol::Square);
        stick(388, 214, true);
        stick(512, 214, false);
        circle(450, 214, 11, part);
        print(450, 214, "PS", ink);
        notes = {
            {true, 62, "L1", L(), {270, 62}, {293, 76}},
            {true, 106, "SHARE", select, {345, 106}, {367, 110}},
            {true, 160, pad_name, move, {270, 160}, {295, 153}},
            {true, 252, stick_name, move, {325, 252}, {374, 226}},
            {false, 62, "R1", R(), {630, 62}, {607, 76}},
            {false, 106, "OPTIONS", begin, {558, 106}, {533, 110}},
            {false, 160, tr("Circle", "C\xC3\xADrculo"), b_input, {645, 160}, {620, 154}},
            {false, 234, tr("Cross", "Cruz"), a_input, {632, 234}, {589, 191}}};
    } else if (nintendo) {
        circle(397, 97, 11, used);   // minus
        circle(504, 97, 11, used);   // plus
        // The two signs drawn as bars: print this small was hard to read.
        const float bar = std::max(2.2f * s, 1.8f);
        d->AddLine(c.at(391, 97), c.at(403, 97), ink_used, bar);
        d->AddLine(c.at(498, 97), c.at(510, 97), ink_used, bar);
        d->AddLine(c.at(504, 91), c.at(504, 103), ink_used, bar);
        box(410, 120, 426, 136, 3, part);   // Capture
        circle(418, 128, 4, body);
        circle(480, 127, 11, part);         // Home
        d->AddCircle(c.at(480, 127), 7.0f * s, edge, 0, 1.2f);
        stick_pro(330, 129, 33, true);
        // A plain cross with an arrow on each arm.
        cross(383, 186, 33, 11.5f);
        triangle(d, c.at(383, 160), 4.0f * s, Arrow::Up, ink_used);
        triangle(d, c.at(383, 212), 4.0f * s, Arrow::Down, ink_used);
        triangle(d, c.at(357, 186), 4.0f * s, Arrow::Left, ink_used);
        triangle(d, c.at(409, 186), 4.0f * s, Arrow::Right, ink_used);
        // In the game SDL names Nintendo's face buttons by their letters.
        face(564, 100, SDL_CONTROLLER_BUTTON_X, "X", Symbol::Cross);
        face(595, 129, SDL_CONTROLLER_BUTTON_A, "A", Symbol::Cross);
        face(564, 158, SDL_CONTROLLER_BUTTON_B, "B", Symbol::Cross);
        face(533, 129, SDL_CONTROLLER_BUTTON_Y, "Y", Symbol::Cross);
        stick_pro(507, 186, 39, false);
        notes = {
            {true, 50, "L", L(), {270, 50}, {311, 55}},
            {true, 89, "\xE2\x80\x93", select, {366, 89}, {385, 94}},
            {true, 158, stick_name, move, {282, 158}, {313, 140}},
            {true, 233, pad_name, move, {325, 233}, {368, 194}},
            {false, 50, "R", R(), {630, 50}, {589, 55}},
            {false, 81, "+", begin, {536, 81}, {516, 94}},
            {false, 142, "A", a_input, {645, 142}, {606, 135}},
            {false, 208, "B", b_input, {625, 208}, {573, 168}}};
    } else {
        circle(403, 128, 10, used);   // Back
        circle(497, 128, 10, used);   // Start
        triangle(d, c.at(403, 128), 4.5f * s, Arrow::Left, ink_used);
        triangle(d, c.at(497, 128), 4.5f * s, Arrow::Right, ink_used);
        print(403, 148, "Back", ink);
        print(497, 148, "Start", ink);
        circle(450, 126, 25, part);   // Guide, large on the 360
        d->AddCircle(c.at(450, 126), 18.0f * s, edge, 0, 2.0f);
        d->AddBezierQuadratic(c.at(439, 115), c.at(450, 122), c.at(461, 137), edge, 2.0f);
        d->AddBezierQuadratic(c.at(461, 115), c.at(450, 122), c.at(439, 137), edge, 2.0f);
        stick_360(318, 114, true);
        // The D-pad: a cross raised from a disc, in its well.
        circle(381, 198, 43, part);
        circle(381, 198, 35, u32(th.accent, 0.38f));
        cross(381, 198, 32, 11);
        face(579, 97, SDL_CONTROLLER_BUTTON_Y, "Y", Symbol::Cross);
        face(610, 129, SDL_CONTROLLER_BUTTON_B, "B", Symbol::Cross);
        face(579, 161, SDL_CONTROLLER_BUTTON_A, "A", Symbol::Cross);
        face(548, 129, SDL_CONTROLLER_BUTTON_X, "X", Symbol::Cross);
        stick_360(514, 197, false);
        notes = {
            {true, 50, "LB", L(), {270, 50}, {310, 56}},
            {true, 74, "Back", select, {376, 74}, {400, 120}},
            {true, 150, stick_name, move, {278, 150}, {303, 126}},
            {true, 236, pad_name, move, {322, 236}, {357, 201}},
            {false, 50, "RB", R(), {630, 50}, {590, 56}},
            {false, 74, "Start", begin, {524, 74}, {500, 120}},
            {false, 129, "B", b_input, {650, 129}, {622, 129}},
            {false, 200, "A", a_input, {630, 200}, {587, 171}}};
    }

    // Names outside the picture; every line ends on its button.
    constexpr float kLeftEdge = 204.0f, kRightEdge = 696.0f;
    const ImU32 line = u32(th.accent);
    for (const Note& n : notes) {
        const ImVec2 from = c.at(n.on_left ? kLeftEdge : kRightEdge, n.y);
        const ImVec2 bend = c.at(n.bend.x, n.bend.y), end = c.at(n.button.x, n.button.y);
        // A dark casing keeps the line legible across lit parts.
        d->AddLine(from, bend, u32(th.panel, 0.9f), 3.5f);
        d->AddLine(bend, end, u32(th.panel, 0.9f), 3.5f);
        d->AddLine(from, bend, line, 1.6f);
        d->AddLine(bend, end, line, 1.6f);
        d->AddCircleFilled(end, 4.0f, u32(th.panel));
        d->AddCircleFilled(end, 2.8f, u32(th.text));
        const char* game = n.game ? n.game : "";
        const float w1 = width_of(small, n.physical), w2 = width_of(strong, game);
        const float total = w1 + 18.0f + w2;
        const float x = n.on_left ? from.x - 5.0f - total : from.x + 5.0f;
        text_at(d, small, {x, from.y - small->FontSize * 0.5f}, ink, n.physical);
        triangle(d, {x + w1 + 9.0f, from.y}, 3.5f, Arrow::Right, ink);
        text_at(d, strong, {x + w1 + 18.0f, from.y - strong->FontSize * 0.5f}, u32(th.text), game);
    }
    ImGui::Dummy({width, height});
}

}  // namespace fsr::controls
