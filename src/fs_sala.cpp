#include "fs_sala.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <system_error>

#include "imgui.h"
#include "imgui_internal.h"
#include "launcher_backend.h"
#include "launcher_binds.h"
#include "launcher_model.h"
#include "launcher_panels.h"
#include "launcher_system_types.h"
#include "launcher_theme.h"

#include "fs_activity.h"
#include "fs_controls.h"
#include "fs_gl_notice.h"
#include "fs_link_sprites.h"
#include "fs_modes.h"
#include "fs_prepare.h"
#include "fs_motion.h"
#include "fs_save.h"
#include "fs_slots_ui.h"
#include "fs_ui_prefs.h"

// Layout units are the launcher's logical units: it scales the whole frame, so
// nothing here multiplies by the display scale.

namespace fsr::sala {
namespace {

using ui::tr;

constexpr float kColumnMax = 1180.0f;   // pages stay this wide on large windows
constexpr float kHeaderHeight = 52.0f;
constexpr float kFooterHeight = 62.0f;
constexpr float kLocalFooterHeight = 52.0f;   // the player cards need the height
constexpr float kControlWidth = 290.0f;

// OriginalFiles: the stock panel, reached from Game files for the save row.
enum class Section { Home, Local, Files, Controls, GameFiles, OriginalFiles, Prepare };
enum class Tab { Play, Settings, Controls, GameFiles, Mods };
enum class Confirm { None, SkipLauncher, RestoreDefaults };
enum class Icon { Four, Nine };

constexpr LngColor rgb(int r, int g, int b, float a = 1.0f) {
    return LngColor{r / 255.0f, g / 255.0f, b / 255.0f, a};
}
ImVec4 vec(const LngColor& c) { return ImVec4(c.r, c.g, c.b, c.a); }
ImU32 u32(const LngColor& c) { return ImGui::GetColorU32(vec(c)); }
// `a` turning into `b` as `t` goes from 0 to 1.
LngColor blend(const LngColor& a, const LngColor& b, float t) {
    return LngColor{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t,
                    a.a + (b.a - a.a) * t};
}

// The focused card of the mock-up: the same lavender in both themes.
constexpr LngColor kCardFill = rgb(188, 170, 238);
constexpr LngColor kCardText = rgb(35, 27, 58);
constexpr LngColor kCardEdgeDark = rgb(218, 206, 255);
constexpr LngColor kCardEdgeLight = rgb(98, 70, 182);

void palette(ui::Theme theme, LauncherTheme& t) {
    const bool light = theme == ui::Theme::Light;
    t.background      = light ? rgb(244, 243, 250) : rgb(27, 27, 45);
    t.background2     = t.background;
    t.panel           = light ? rgb(255, 255, 255) : rgb(47, 48, 72);
    t.panel_hovered   = light ? rgb(238, 235, 250) : rgb(58, 59, 88);
    t.control         = light ? rgb(232, 229, 246) : rgb(68, 70, 100);
    t.control_hovered = light ? rgb(219, 213, 242) : rgb(84, 86, 120);
    t.border          = light ? rgb(212, 208, 232) : rgb(66, 67, 94);
    t.accent          = light ? rgb(106, 78, 190) : rgb(188, 170, 238);
    t.accent_dim      = light ? rgb(84, 58, 160) : rgb(143, 123, 200);
    t.accent_text     = light ? rgb(255, 255, 255) : rgb(35, 27, 58);
    t.accent2         = light ? rgb(94, 66, 176) : rgb(188, 170, 238);
    t.text            = light ? rgb(31, 26, 52) : rgb(244, 243, 255);
    t.text_muted      = light ? rgb(85, 80, 112) : rgb(196, 194, 218);
    t.good            = light ? rgb(23, 115, 74) : rgb(127, 224, 176);
    t.warn            = light ? rgb(140, 85, 0) : rgb(242, 192, 96);
    t.focus_ring      = light ? rgb(112, 82, 205) : rgb(214, 201, 255);
    t.scanline        = rgb(0, 0, 0, 0.0f);
    t.scanlines       = 0;
    t.radius_sm       = 8.0f;
    t.radius_lg       = 14.0f;
    t.focus_ring_width = 3.0f;
}

std::string asset_path(const char* relative) {
    char* base = SDL_GetBasePath();
    std::string path = base ? base : "";
    SDL_free(base);
    return path + relative;
}

}  // namespace

void theme_colours(ui::Theme theme, LauncherTheme& colours) { palette(theme, colours); }

struct Launcher::Impl {
    explicit Impl(Setup s);

    Setup setup;
    Result result;
    ui::Prefs prefs;
    LauncherHostUi hooks{};

    Section section = Section::Home;
    std::unique_ptr<SlotPanel> panel;   // the file screen, while the launcher runs
    std::string panel_rom;              // the ROM it was made for

    motion::Motion moves;   // transitions; they only change the picture
    bool restyle = true;
    ImFont* title_font = nullptr;
    ImFont* card_font = nullptr;
    ImFont* strong_font = nullptr;
    ImFont* small_font = nullptr;

    // Keyboard and pad focus. Dear ImGui returns it from a dialog or a list to
    // the control that opened it; `restore` names the item to focus after a
    // change of page.
    std::string restore;
    bool files_from_local = false;   // the files page was opened by Local play
    // Game files: the ROM it last showed, to move the focus on when a pick is
    // accepted, and whether that file's details have been copied.
    std::string shown_rom;
    bool rom_page_seen = false;
    bool details_copied = false;
    // The panel holds a plan of local play: coming back keeps who plays which.
    bool local_planned = false;
    LinkSprites sprites;   // its four seats' pictures, from the player's ROM
    InputActivity activity;   // which devices are sending the game's input
    // --slot is the developer's single-player route and keeps working.
    bool single_offered() const { return kSinglePlayerOffered || setup.fixed_slot >= 0; }
    // What the last frame left under way, read before this one takes its input:
    // a Back press that ends one of these must not also leave the page.
    int popups_open = 0;        // open dialogs and lists
    bool editing = false;       // a control being adjusted
    bool in_panel = false;      // focus inside a stock panel
    bool was_capturing = false; // a key or button being bound
    // The selection, for a Back on Home: there is nowhere to go, and Dear ImGui
    // would drop it, leaving the next confirm with nothing to press.
    ImGuiID selected = 0;
    ImGuiID selected_scope = 0;
    ImGuiWindow* selected_window = nullptr;
    LngView last_view = LNG_VIEW_DASHBOARD;
    Confirm confirm = Confirm::None;
    bool confirm_opening = false;
    bool mods_asked = false;    // the notice about Mods is to be opened
    // Two devices, kept apart: the one navigating (the footer's hints) and the
    // one chosen on Controls (its map).
    controls::Device nav_device = controls::Device::Keyboard;
    controls::Device map_device = controls::Device::Keyboard;
    // Preparing the game (docs/DESIGN.md section 12).
    std::unique_ptr<prepare::Job> job;
    bool cancel_asked = false;
    bool busy_other = false;     // another window holds the folder's lock
    bool busy_asked = false;
    bool handoff_failed = false;
    prepare::Stage seen_stage = prepare::Stage::Idle;
    // --open-local: Local play opens by itself once the remembered ROM is accepted.
    bool open_local_pending = false;
    int open_local_frames = 0;
    bool tabs_armed = false;    // the tab buttons have been seen released and free
    int bind_in_view = -1;      // the keyboard assignment last scrolled into view
    std::string notice;         // shown on the page it was raised for
    float column_x = 0.0f;
    float column_w = 0.0f;

    // ---- hooks --------------------------------------------------------------
    int theme_hook(LauncherTheme* theme);
    void fonts_hook(float density);
    void style_hook();
    int header(LauncherModel* m, const LauncherTheme& th);
    int body(LauncherModel* m, const LauncherTheme& th);
    float footer_height(const LauncherModel* m) const;
    void footer(LauncherModel* m, const LauncherTheme& th);
    void closing();

    // ---- helpers ------------------------------------------------------------
    static bool netplay_view(LngView v) {
        return v == LNG_VIEW_NETPLAY || v == LNG_VIEW_NETPLAY_MODE ||
               v == LNG_VIEW_NETPLAY_SIGNIN || v == LNG_VIEW_LOBBY;
    }
    static bool playable(const LauncherModel* m) {
        return launcher_model_can_launch(m) || launcher_model_bios_blocks_play(m);
    }
    void measure_column();
    void focus_before(const char* name);
    void go(LauncherModel* m, Tab tab);
    void go_back(LauncherModel* m);
    void keep_selection();
    SlotPanel& files(const LauncherModel* m);
    void start(LauncherModel* m, Pick pick, int slot);
    void need_game_files(LauncherModel* m);
    void show_local(LauncherModel* m, const char* focus);
    void local_page(LauncherModel* m, const LauncherTheme& th);
    // What one card needs of the page's frame.
    struct Seats {
        const std::vector<LocalPad>& pads;
        std::uint64_t now = 0;
        bool key_lit = false;
    };
    void player_card(const LauncherTheme& th, const Seats& seats, int p, ImVec2 at, ImVec2 size);
    void save_prefs();

    void text(ImFont* font, const LngColor& c, const char* s);
    void heading(const LauncherTheme& th, const char* s);
    bool tab_button(const LauncherTheme& th, const char* name, const char* label, bool active,
                    bool enabled, float width);
    bool card(const LauncherTheme& th, const char* name, Icon icon, int shade, const char* title,
              const char* subtitle, const char* badge, ImVec2 size, bool enabled);
    float row_height = 0.0f;   // of the settings row begun last
    bool choice_focused = false;    // the keys or the pad are on the last choice
    bool language_in_view = false;  // the page has scrolled for the language row
    ImVec2 row_begin(const LauncherTheme& th, const char* label, const char* help);
    void row_end(ImVec2 origin);
    bool choice(const LauncherTheme& th, const char* name, const char* label, const char* help,
                const char* const* items, int count, int& value, bool enabled = true);

    void home(LauncherModel* m, const LauncherTheme& th);
    void file_page(LauncherModel* m, const LauncherTheme& th);
    void settings(LauncherModel* m, const LauncherTheme& th);
    void game_files(LauncherModel* m, const LauncherTheme& th);
    bool files_section() const {
        return section == Section::GameFiles || section == Section::OriginalFiles ||
               section == Section::Prepare;
    }
    // Option B: the launcher-only program makes the game on the player's PC.
    bool prepare_mode() const { return !setup.prepare_root.empty(); }
    bool preparing() const { return job && job->running(); }
    // Asked at every frame of the file pages. is_ready() reads the whole program to check its
    // digest, so the answer is kept while the marker and the program keep the same time and size.
    bool prepared() const {
        if (setup.ignore_marker) return false;
        namespace fs = std::filesystem;
        std::error_code ec;
        std::string key;
        for (const char* name : {prepare::kMarkerName, prepare::kProgramName}) {
            const fs::path file = fs::path(setup.prepare_root) / name;
            const auto when = fs::last_write_time(file, ec);
            key += ec ? std::string("-") : std::to_string(when.time_since_epoch().count());
            const auto bytes = fs::file_size(file, ec);
            key += ec ? std::string("/-;") : "/" + std::to_string(bytes) + ";";
        }
        if (ready_valid && ready_key == key) return ready_value;
        ready_value = prepare::is_ready(setup.prepare_root, setup.rom_sha1, setup.build);
        ready_key = key;
        ready_valid = true;
        return ready_value;
    }
    mutable bool ready_valid = false;
    mutable bool ready_value = false;
    mutable std::string ready_key;
    void enter_prepare(LauncherModel* m);
    bool handoff(LauncherModel* m);
    void start_prepare(LauncherModel* m);
    void prepare_page(LauncherModel* m, const LauncherTheme& th);
    void stock_page(LauncherModel* m, const LauncherTheme& th, const char* title,
                    const char* const* panels);
    void controls_page(LauncherModel* m, const LauncherTheme& th);
    void keyboard_assignments(LauncherModel* m, const LauncherTheme& th, float width);
    void hotkeys(LauncherModel* m, const LauncherTheme& th, float width);
    bool pill(const LauncherTheme& th, const char* name, const char* label, bool active,
              float width, float height = 40.0f);
    void switch_tab(LauncherModel* m, Tab active, bool free);
    void confirm_dialog(LauncherModel* m, const LauncherTheme& th);
    void mods_notice(const LauncherTheme& th);
};

Launcher::Impl::Impl(Setup s) : setup(std::move(s)) {
    ui::load(setup.ui_file, prefs);
    ui::set_language(prefs.language);
    result.local = setup.local;
    open_local_pending = setup.open_local;
    // The main action starts with the focus.
    restore = single_offered() ? "card.play" : "card.local";

    hooks.ctx = this;
    hooks.min_width = 800;
    hooks.min_height = 600;
    hooks.theme = [](void* c, LauncherTheme* t) { return static_cast<Impl*>(c)->theme_hook(t); };
    hooks.fonts = [](void* c, float d) { static_cast<Impl*>(c)->fonts_hook(d); };
    hooks.style = [](void* c) { static_cast<Impl*>(c)->style_hook(); };
    hooks.header = [](void* c, LauncherModel* m, const LauncherTheme* t) {
        return static_cast<Impl*>(c)->header(m, *t);
    };
    hooks.body = [](void* c, LauncherModel* m, const LauncherTheme* t) {
        return static_cast<Impl*>(c)->body(m, *t);
    };
    hooks.footer_height = [](void* c, const LauncherModel* m) {
        return static_cast<Impl*>(c)->footer_height(m);
    };
    hooks.footer = [](void* c, LauncherModel* m, const LauncherTheme* t) {
        static_cast<Impl*>(c)->footer(m, *t);
    };
    hooks.closing = [](void* c) { static_cast<Impl*>(c)->closing(); };
    // No OpenGL 3.3: the notice in the language chosen above, then the launcher closes.
    hooks.gl_failed = [](void*, const char* detail) { report_gl_failure("launcher", detail); };
}

Launcher::Launcher(Setup setup) : impl_(std::make_unique<Impl>(std::move(setup))) {
    launcher_backend_set_host_ui(&impl_->hooks);
}

Launcher::~Launcher() { launcher_backend_set_host_ui(nullptr); }

const Result& Launcher::result() const { return impl_->result; }

// ---- theme, fonts, style ------------------------------------------------------

// Runs before every frame, which makes it the place to see what the last one
// left under way: Dear ImGui acts on a cancel press as the new frame starts.
int Launcher::Impl::theme_hook(LauncherTheme* theme) {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    result.shown = true;
    popups_open = g.OpenPopupStack.Size;
    editing = g.ActiveId != 0;
    selected = g.NavCursorVisible ? g.NavId : 0;
    selected_scope = g.NavFocusScopeId;
    selected_window = g.NavWindow;
    // The stock pages' panels are entered and left like windows of their own.
    const ImGuiWindow* nav = g.NavWindow;
    in_panel = nav && (nav->Flags & ImGuiWindowFlags_ChildWindow) &&
               !(nav->ChildFlags & ImGuiChildFlags_NavFlattened);
    palette(prefs.theme, *theme);
    const bool changed = restyle;
    restyle = false;
    return changed ? 1 : 0;
}

void Launcher::Impl::fonts_hook(float density) {
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    static const ImWchar kLatin[] = {0x0020, 0x00FF, 0x0152, 0x0153, 0x2010, 0x2027, 0};
    static const ImWchar kLigatures[] = {0x0152, 0x0153, 0x2019, 0x2019, 0};
    const std::string regular = asset_path("assets/fonts/LatoLatin-Regular.ttf");
    const std::string bold = asset_path("assets/fonts/LatoLatin-Bold.ttf");
    const auto add = [&](const std::string& file, float size, const ImWchar* ranges, bool merge) {
        if (!std::ifstream(file).good()) return static_cast<ImFont*>(nullptr);
        ImFontConfig config;
        config.OversampleH = 2;
        config.OversampleV = 2;
        config.RasterizerDensity = density;
        config.MergeMode = merge;
        return atlas->AddFontFromFileTTF(file.c_str(), size, &config, ranges);
    };
    // The name grid uses two letters the launcher's own font does not load.
    add(regular, 18.0f, kLigatures, true);
    title_font = add(bold, 38.0f, kLatin, false);
    card_font = add(bold, 27.0f, kLatin, false);
    strong_font = add(bold, 19.0f, kLatin, false);
    small_font = add(regular, 15.0f, kLatin, false);
}

// What the stock style leaves in Dear ImGui's dark defaults.
void Launcher::Impl::style_hook() {
    LauncherTheme t = launcher_theme_default();
    palette(prefs.theme, t);
    ImGuiStyle& style = ImGui::GetStyle();
    // The page reaches the window's edges with no outline; dialogs keep their
    // rounded corners (WindowRounding) over a dimmed page.
    style.WindowBorderSize = 0.0f;
    style.PopupRounding = t.radius_lg;
    style.PopupBorderSize = 1.0f;
    ImVec4* c = style.Colors;
    c[ImGuiCol_TitleBg] = vec(t.panel);
    c[ImGuiCol_TitleBgActive] = vec(t.control);
    c[ImGuiCol_TitleBgCollapsed] = vec(t.panel);
    c[ImGuiCol_PopupBg] = vec(t.panel);
    c[ImGuiCol_ButtonActive] = vec(t.accent_dim);
    c[ImGuiCol_HeaderActive] = vec(t.control_hovered);
    c[ImGuiCol_SliderGrab] = vec(t.accent);
    c[ImGuiCol_SliderGrabActive] = vec(t.accent_dim);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.55f);
    c[ImGuiCol_TextSelectedBg] = ImVec4(t.accent.r, t.accent.g, t.accent.b, 0.35f);
    c[ImGuiCol_Tab] = vec(t.control);
    c[ImGuiCol_TabHovered] = vec(t.control_hovered);
    c[ImGuiCol_TabSelected] = vec(t.control_hovered);
    c[ImGuiCol_TableHeaderBg] = vec(t.control);
    c[ImGuiCol_TableBorderStrong] = vec(t.border);
    c[ImGuiCol_TableBorderLight] = vec(t.border);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(t.text.r, t.text.g, t.text.b, 0.04f);
    c[ImGuiCol_PlotHistogram] = vec(t.accent);
}

// ---- navigation ---------------------------------------------------------------

void Launcher::Impl::measure_column() {
    const float available = ImGui::GetContentRegionAvail().x;
    column_w = std::min(available, kColumnMax);
    column_x = ImGui::GetCursorPosX() + (available - column_w) * 0.5f;
}

void Launcher::Impl::focus_before(const char* name) {
    if (restore != name) return;
    ImGui::SetKeyboardFocusHere();
    ImGui::SetNavCursorVisible(true);   // show where the focus went
    restore.clear();
}

void Launcher::Impl::go(LauncherModel* m, Tab tab) {
    if (preparing()) return;   // the tools are running: stay on their page
    launcher_model_cancel_capture(m);
    launcher_model_cancel_hk_capture(m);
    launcher_model_cancel_camera_capture(m);
    result.pick = Pick::None;
    files_from_local = false;
    notice.clear();
    switch (tab) {
        case Tab::Play:
            section = Section::Home;
            launcher_model_set_view(m, LNG_VIEW_DASHBOARD);
            break;
        case Tab::Settings:
            launcher_model_set_view(m, LNG_VIEW_SETTINGS);
            break;
        case Tab::Controls:
            section = Section::Controls;
            launcher_model_set_view(m, LNG_VIEW_DASHBOARD);
            break;
        case Tab::GameFiles:
            section = Section::GameFiles;
            launcher_model_set_view(m, LNG_VIEW_DASHBOARD);
            break;
        case Tab::Mods:
            launcher_model_set_view(m, LNG_VIEW_MODS);
            break;
    }
}

void Launcher::Impl::go_back(LauncherModel* m) {
    if (preparing()) return;   // only Cancel leaves a running preparation
    if (m->view == LNG_VIEW_DASHBOARD && section == Section::Prepare) {
        job.reset();
        go(m, Tab::GameFiles);
        restore = "files.browse";
        return;
    }
    if (m->view == LNG_VIEW_CONTROLLER) {
        go(m, Tab::Controls);
        restore = "tab.controls";
        return;
    }
    if (m->view == LNG_VIEW_DASHBOARD && section == Section::Files && files_from_local) {
        show_local(m, "local.files");   // back to where the files were opened
        return;
    }
    if (m->view == LNG_VIEW_DASHBOARD && section == Section::OriginalFiles) {
        go(m, Tab::GameFiles);
        restore = "files.original";
        return;
    }
    const char* from = nullptr;
    if (m->view == LNG_VIEW_SETTINGS) {
        from = "tab.settings";
    } else if (m->view == LNG_VIEW_MODS) {
        from = "tab.mods";
    } else if (m->view == LNG_VIEW_DASHBOARD) {
        if (section == Section::Home) return;   // nowhere further back
        from = section == Section::Local      ? "card.local"
               : section == Section::Files    ? (single_offered() ? "card.play" : "card.local")
               : section == Section::Controls ? "tab.controls"
                                              : "tab.files";
    }
    go(m, Tab::Play);
    restore = from ? from : (single_offered() ? "card.play" : "card.local");
}

// Puts the selection back as it was before this frame's cancel.
void Launcher::Impl::keep_selection() {
    if (!selected || !selected_window) return;
    ImGui::FocusWindow(selected_window);
    ImGui::SetNavID(selected, ImGuiNavLayer_Main, selected_scope,
                    selected_window->NavRectRel[ImGuiNavLayer_Main]);
    ImGui::SetNavCursorVisible(true);
}

SlotPanel& Launcher::Impl::files(const LauncherModel* m) {
    const char* rom = launcher_model_effective_rom_path(m);
    const std::string chosen = rom ? rom : "";
    // Another ROM may mean another .sav, and a new save is built from it.
    if (!panel || panel_rom != chosen) {
        if (panel) result.local = panel->local();
        SlotScreen screen;
        screen.save_path = setup.save_path(chosen);
        screen.rom_path = std::filesystem::path(chosen);
        screen.local = result.local;
        panel = std::make_unique<SlotPanel>(screen);
        panel_rom = chosen;
        sprites.load(screen.rom_path, setup.rom_sha1);
        local_planned = false;
    }
    return *panel;
}

// The player chose how to play: the launcher's own PLAY does the rest.
void Launcher::Impl::start(LauncherModel* m, Pick pick, int slot) {
    if (prepare_mode() && !prepared()) {   // nothing to run yet
        enter_prepare(m);
        return;
    }
    result.pick = pick;
    result.slot = slot;
    if (!launcher_backend_request_play(m)) need_game_files(m);
}

void Launcher::Impl::need_game_files(LauncherModel* m) {
    go(m, Tab::GameFiles);
    // The page says what the ROM lacks; the reference build (section 8.2) also
    // asks for a BIOS.
    if (m->has_bios) {
        notice = tr("Choose your game ROM and GBA BIOS first.",
                    "Elige primero la ROM del juego y la BIOS de GBA.");
    }
    restore = "files.browse";
}

// The Local play page. The first time, player N gets the N-th file in use; from
// then on the plan is as it was left.
void Launcher::Impl::show_local(LauncherModel* m, const char* focus) {
    if (prepare_mode()) {
        if (prepared()) {   // made meanwhile (by another window): go on in the game
            if (!handoff(m)) need_game_files(m);
        } else {
            enter_prepare(m);   // the game is made first
        }
        return;
    }
    go(m, Tab::Play);
    SlotPanel& local = files(m);
    if (local_planned) local.reopen_local();
    else local.open_local();
    local_planned = true;
    section = Section::Local;
    restore = focus;
}

void Launcher::Impl::enter_prepare(LauncherModel* m) {
    if (!preparing()) {
        job.reset();
        cancel_asked = false;
        handoff_failed = false;
        result.handoff = false;
    }
    go(m, Tab::GameFiles);
    section = Section::Prepare;
    notice.clear();
    restore = "prepare.start";
}

// The prepared game takes over: the launcher's own PLAY ends this run and main starts it.
bool Launcher::Impl::handoff(LauncherModel* m) {
    result.handoff = true;
    const int played = launcher_backend_request_play(m);
    std::fprintf(stderr, "[fsr] prepared: asking the launcher to hand over (%d)\n", played);
    if (!played) {
        result.handoff = false;
        handoff_failed = true;
    }
    return played != 0;
}

void Launcher::Impl::start_prepare(LauncherModel* m) {
    if (!launcher_model_rom_verified(m)) return;   // the marker names the accepted ROM
    prepare::Request request;
    request.root = setup.prepare_root;
    request.rom = std::filesystem::path(m->rom_full);
    request.rom_sha1 = setup.rom_sha1;
    request.build = setup.build;
    job = std::make_unique<prepare::Job>(request);
    cancel_asked = false;
    handoff_failed = false;
    result.handoff = false;
    seen_stage = prepare::Stage::Idle;
    job->start();
    restore = "prepare.cancel";
}

void Launcher::Impl::save_prefs() {
    std::string error;
    if (!ui::save(setup.ui_file, prefs, &error)) {
        std::fprintf(stderr, "[fsr] launcher look not saved: %s\n", error.c_str());
        notice = tr("Theme and language could not be saved.",
                    "No se pudieron guardar el tema y el idioma.");
    }
}

// ---- widgets --------------------------------------------------------------------

void Launcher::Impl::text(ImFont* font, const LngColor& c, const char* s) {
    ImGui::PushFont(font);
    ImGui::PushStyleColor(ImGuiCol_Text, vec(c));
    ImGui::TextUnformatted(s);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void Launcher::Impl::heading(const LauncherTheme& th, const char* s) {
    text(title_font, th.text, s);
    if (!notice.empty()) text(nullptr, th.warn, notice.c_str());
    ImGui::Dummy(ImVec2(0.0f, 4.0f));
}

bool Launcher::Impl::tab_button(const LauncherTheme& th, const char* name, const char* label,
                                bool active, bool enabled, float width) {
    const ImVec2 size(width, 36.0f);
    focus_before(name);
    ImGui::BeginDisabled(!enabled);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(name, size, ImGuiButtonFlags_EnableNav);
    const bool hot = ImGui::IsItemHovered();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 end(at.x + size.x, at.y + size.y);
    const float lit = moves.highlight(name, hot);   // fades with the ring's travel
    if (lit > 0.0f) {
        LngColor fill = th.panel;
        fill.a *= lit;
        draw->AddRectFilled(at, end, u32(fill), th.radius_sm);
    }
    const ImVec2 extent = ImGui::CalcTextSize(label);
    draw->AddText(ImVec2(at.x + (size.x - extent.x) * 0.5f, at.y + (size.y - extent.y) * 0.5f),
                  u32(active ? th.text : blend(th.text_muted, th.text, lit)), label);
    ImGui::EndDisabled();
    return clicked;
}

// The mock-up's block of squares and circles.
void card_icon(ImDrawList* draw, ImVec2 at, Icon icon, int shade, float lit, bool light) {
    static const LngColor kPlain[2][4] = {
        {rgb(112, 111, 143), rgb(82, 90, 124), rgb(131, 133, 156), rgb(113, 111, 140)},
        {rgb(88, 106, 134), rgb(81, 95, 118), rgb(117, 129, 150), rgb(87, 106, 135)}};
    static const LngColor kPale[2][4] = {
        {rgb(170, 164, 200), rgb(196, 192, 222), rgb(150, 146, 182), rgb(180, 174, 210)},
        {rgb(150, 172, 202), rgb(182, 198, 222), rgb(134, 154, 188), rgb(166, 186, 214)}};
    static const LngColor kLit[3] = {rgb(120, 99, 160), rgb(160, 139, 203), rgb(215, 202, 246)};
    const int side = icon == Icon::Nine ? 3 : 2;
    constexpr float kCell = 24.0f, kGap = 4.0f;
    for (int row = 0; row < side; ++row) {
        for (int col = 0; col < side; ++col) {
            const int index = row * side + col;
            const LngColor c = blend((light ? kPale : kPlain)[shade][index % 4],
                                     kLit[(row + 2 * col) % 3], lit);
            const ImVec2 a(at.x + col * (kCell + kGap), at.y + row * (kCell + kGap));
            const ImVec2 b(a.x + kCell, a.y + kCell);
            const bool round = side == 2 ? (index == 1 || index == 2) : (index % 2 == 1);
            if (round) {
                draw->AddCircleFilled(ImVec2(a.x + kCell * 0.5f, a.y + kCell * 0.5f),
                                      kCell * 0.5f, u32(c));
            } else {
                draw->AddRectFilled(a, b, u32(c), index == 3 ? 7.0f : 2.0f);
            }
        }
    }
}

bool Launcher::Impl::card(const LauncherTheme& th, const char* name, Icon icon, int shade,
                          const char* title, const char* subtitle, const char* badge, ImVec2 size,
                          bool enabled) {
    focus_before(name);
    ImGui::BeginDisabled(!enabled);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(name, size, ImGuiButtonFlags_EnableNav);
    // The lit card is its own focus mark; no second outline around it.
    if (ImGui::IsItemFocused()) moves.own_mark();
    const bool nav = ImGui::IsItemFocused() && ImGui::GetIO().NavVisible;
    // One card is lit: the one under the mouse, else the keyboard's or pad's.
    const bool wanted = enabled && (ImGui::IsItemHovered() || nav);
    const float lit = moves.highlight(name, wanted);
    const bool light = prefs.theme == ui::Theme::Light;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 end(at.x + size.x, at.y + size.y);
    draw->AddRectFilled(at, end, u32(blend(th.panel, kCardFill, lit)), th.radius_lg);
    if (light && lit < 1.0f) draw->AddRect(at, end, u32(th.border), th.radius_lg, 0, 1.0f);
    if (lit > 0.0f) {
        LngColor edge = light ? kCardEdgeLight : kCardEdgeDark;
        edge.a *= lit;
        draw->AddRect(at, end, u32(edge), th.radius_lg, 0, 4.0f);
    }

    ImFont* big = card_font ? card_font : ImGui::GetFont();
    ImFont* body_font = ImGui::GetFont();
    const float pad = 22.0f, wrap = size.x - pad * 2.0f;
    const float sub_h = body_font->CalcTextSizeA(body_font->FontSize, FLT_MAX, wrap, subtitle).y;
    const float title_h = big->CalcTextSizeA(big->FontSize, FLT_MAX, wrap, title).y;
    const float sub_y = end.y - pad - sub_h;
    const float title_y = sub_y - 8.0f - title_h;
    const float icon_h = icon == Icon::Nine ? 80.0f : 52.0f;
    if (title_y - at.y > pad + icon_h + 6.0f) {   // only where it fits above the text
        card_icon(draw, ImVec2(at.x + pad, at.y + pad), icon, shade, lit, light);
    }
    const ImU32 main = u32(blend(enabled ? th.text : th.text_muted, kCardText, lit));
    draw->AddText(big, big->FontSize, ImVec2(at.x + pad, title_y), main, title, nullptr, wrap);
    draw->AddText(body_font, body_font->FontSize, ImVec2(at.x + pad, sub_y),
                  u32(blend(th.text_muted, kCardText, lit)), subtitle, nullptr, wrap);
    ImGui::EndDisabled();
    if (badge) {   // drawn at full strength over the dimmed card
        ImFont* strong = strong_font ? strong_font : body_font;
        const ImVec2 extent = strong->CalcTextSizeA(strong->FontSize, FLT_MAX, 0.0f, badge);
        const ImVec2 b(end.x - 16.0f, at.y + 16.0f + extent.y + 12.0f);
        const ImVec2 a(b.x - extent.x - 24.0f, at.y + 16.0f);
        draw->AddRectFilled(a, b, u32(th.accent), (b.y - a.y) * 0.5f);
        draw->AddText(strong, strong->FontSize, ImVec2(a.x + 12.0f, a.y + 6.0f),
                      u32(th.accent_text), badge);
    }
    return clicked;
}

// A settings row: label (and help) on the left, the control on the right.
ImVec2 Launcher::Impl::row_begin(const LauncherTheme& th, const char* label, const char* help) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    ImFont* strong = strong_font ? strong_font : ImGui::GetFont();
    ImFont* small = small_font ? small_font : ImGui::GetFont();
    // The help wraps left of the control, and a long one makes the row taller.
    const float wrap = width - kControlWidth - 18.0f * 3.0f;
    const float help_h =
        help ? small->CalcTextSizeA(small->FontSize, FLT_MAX, wrap, help).y : 0.0f;
    const float height = help ? std::max(72.0f, 42.0f + help_h + 12.0f) : 60.0f;
    row_height = height;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(at, ImVec2(at.x + width, at.y + height), u32(th.panel), th.radius_sm);
    if (prefs.theme == ui::Theme::Light) {
        draw->AddRect(at, ImVec2(at.x + width, at.y + height), u32(th.border), th.radius_sm);
    }
    const float label_y = help ? at.y + 14.0f : at.y + (height - strong->FontSize) * 0.5f;
    draw->AddText(strong, strong->FontSize, ImVec2(at.x + 18.0f, label_y), u32(th.text), label);
    if (help) {
        draw->AddText(small, small->FontSize, ImVec2(at.x + 18.0f, at.y + 42.0f),
                      u32(th.text_muted), help, nullptr, wrap);
    }
    ImGui::SetCursorScreenPos(ImVec2(at.x + width - kControlWidth - 18.0f,
                                     at.y + (height - ImGui::GetFrameHeight()) * 0.5f));
    ImGui::SetNextItemWidth(kControlWidth);
    return at;
}

void Launcher::Impl::row_end(ImVec2 origin) {
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(ImGui::GetContentRegionAvail().x, row_height));
}

bool Launcher::Impl::choice(const LauncherTheme& th, const char* name, const char* label,
                            const char* help, const char* const* items, int count, int& value,
                            bool enabled) {
    const ImVec2 at = row_begin(th, label, help);
    focus_before(name);
    ImGui::PushID(name);
    ImGui::BeginDisabled(!enabled);
    const bool changed = ImGui::Combo("##value", &value, items, count);
    choice_focused = ImGui::IsItemFocused() && ImGui::GetIO().NavVisible;
    ImGui::EndDisabled();
    ImGui::PopID();
    row_end(at);
    return changed;
}

// ---- header and footer ----------------------------------------------------------

int Launcher::Impl::header(LauncherModel* m, const LauncherTheme& th) {
    if (!kModsOffered && m->view == LNG_VIEW_MODS) {
        // The stock launcher sends the player there when a patch or a mod cannot
        // be prepared: stay on the page and show the notice instead.
        launcher_model_set_view(m, last_view == LNG_VIEW_MODS ? LNG_VIEW_DASHBOARD : last_view);
        result.pick = Pick::None;
        mods_asked = true;
    }
    if (!kOnlineOffered && netplay_view(m->view)) {
        // The one way into the netplay pages, whatever asked for them.
        launcher_model_set_view(m, LNG_VIEW_DASHBOARD);
        section = Section::Home;
        restore = "card.local";
    }
    const LngView previous = last_view;
    last_view = m->view;
    if (netplay_view(m->view)) {
        // The stock pages keep their own header and Back.
        section = Section::Home;
        return 0;
    }
    if (netplay_view(previous)) restore = "card.netplay";
    moves.begin();
    nav_device = controls::navigating(nav_device);

    const ImGuiIO& io = ImGui::GetIO();
    const bool back = ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
                      ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
    // Not when the press closed a list or a dialog, left a panel, ended an edit
    // or was the button being bound: that capture ends before the frame, and a
    // pad's B then reads as a new press.
    const bool capturing = m->capturing || m->hk_capturing || m->camera_capturing;
    if (back && popups_open == 0 && !in_panel && !editing && !io.WantTextInput &&
               !capturing && !was_capturing) {
        if (m->view == LNG_VIEW_DASHBOARD && section == Section::Home) keep_selection();
        else go_back(m);
    }
    const bool free_for_tabs = popups_open == 0 && !editing && !io.WantTextInput && !capturing &&
                               !was_capturing && !mods_asked && confirm == Confirm::None;
    was_capturing = capturing;
    Tab shown = Tab::Play;
    if (m->view == LNG_VIEW_SETTINGS) shown = Tab::Settings;
    else if (m->view == LNG_VIEW_CONTROLLER || (m->view == LNG_VIEW_DASHBOARD &&
                                               section == Section::Controls)) {
        shown = Tab::Controls;
    } else if (files_section()) {
        shown = Tab::GameFiles;
    }
    switch_tab(m, shown, free_for_tabs);

    measure_column();
    const float top = ImGui::GetCursorPosY();
    ImGui::SetCursorPosX(column_x);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    static const LngColor kBrand[4] = {rgb(196, 178, 245), rgb(163, 170, 238),
                                       rgb(152, 205, 196), rgb(226, 210, 176)};
    for (int i = 0; i < 4; ++i) {
        const ImVec2 a(at.x + (i % 2) * 14.0f, at.y + 5.0f + (i / 2) * 14.0f);
        draw->AddRectFilled(a, ImVec2(a.x + 12.0f, a.y + 12.0f), u32(kBrand[i]), 3.0f);
    }
    ImFont* strong = strong_font ? strong_font : ImGui::GetFont();
    const char* brand = "FourSwordsRecomp";
    draw->AddText(strong, strong->FontSize,
                  ImVec2(at.x + 36.0f, at.y + 18.0f - strong->FontSize * 0.5f), u32(th.text),
                  brand);
    const float brand_w =
        36.0f + strong->CalcTextSizeA(strong->FontSize, FLT_MAX, 0.0f, brand).x;

    const char* labels[5] = {tr("Play", "Jugar"), tr("Settings", "Ajustes"),
                             tr("Controls", "Controles"),
                             tr("Game files", "Archivos del juego"), "Mods"};
    static const char* const names[5] = {"tab.play", "tab.settings", "tab.controls",
                                         "tab.files", "tab.mods"};
    float widths = 0.0f;
    for (const char* label : labels) widths += ImGui::CalcTextSize(label).x;
    // The tabs share what the brand leaves, so they fit at 800 wide.
    const float pad = std::clamp((column_w - brand_w - widths - 32.0f) / 10.0f, 6.0f, 22.0f);
    float x = column_x + column_w - widths - pad * 10.0f - 2.0f * 4;

    Tab active = Tab::Play;
    if (m->view == LNG_VIEW_SETTINGS) active = Tab::Settings;
    else if (m->view == LNG_VIEW_MODS) active = Tab::Mods;
    else if (m->view == LNG_VIEW_CONTROLLER || section == Section::Controls) active = Tab::Controls;
    else if (files_section()) active = Tab::GameFiles;

    float underline_x = 0.0f, underline_y = 0.0f;
    for (int i = 0; i < 5; ++i) {
        const float width = ImGui::CalcTextSize(labels[i]).x + pad * 2.0f;
        ImGui::SetCursorPos(ImVec2(x, top));
        if (static_cast<int>(active) == i) {
            const ImVec2 at_tab = ImGui::GetCursorScreenPos();
            underline_x = at_tab.x + width * 0.5f;
            underline_y = at_tab.y + 36.0f;
        }
        const bool mods = i == static_cast<int>(Tab::Mods);
        const bool enabled = !mods || !kModsOffered || m->mods != nullptr;
        if (tab_button(th, names[i], labels[i], static_cast<int>(active) == i, enabled, width)) {
            if (mods && !kModsOffered) mods_asked = true;   // over the page shown
            else go(m, static_cast<Tab>(i));
        }
        x += width + 2.0f;
    }
    // Under the tab that is active now, gliding there from the last one. A tab
    // pressed this frame is underlined from the next.
    const float line_x = moves.underline(static_cast<int>(active), underline_x);
    draw->AddRectFilled(ImVec2(line_x - 18.0f, underline_y + 5.0f),
                        ImVec2(line_x + 18.0f, underline_y + 9.0f), u32(th.accent), 2.0f);

    ImGui::SetCursorPos(ImVec2(column_x, top + kHeaderHeight));
    const ImVec2 line = ImGui::GetCursorScreenPos();
    draw->AddRectFilled(line, ImVec2(line.x + column_w, line.y + 1.0f), u32(th.border));
    ImGui::Dummy(ImVec2(column_w, 10.0f));
    return 1;
}

// LB/RB (L/R, L1/R1) or Q/E: the tab beside the one shown. A press made while a
// dialog or a list is open, a control is being adjusted or an input is being
// bound belongs to that, and so does the same press until it is released.
void Launcher::Impl::switch_tab(LauncherModel* m, Tab active, bool free) {
    const auto pressed = [](ImGuiKey pad, ImGuiKey key) {
        return ImGui::IsKeyPressed(pad, false) || ImGui::IsKeyPressed(key, false);
    };
    const bool left = pressed(ImGuiKey_GamepadL1, ImGuiKey_Q);
    const bool right = pressed(ImGuiKey_GamepadR1, ImGuiKey_E);
    const bool armed = tabs_armed;
    tabs_armed = free && !ImGui::IsKeyDown(ImGuiKey_GamepadL1) &&
                 !ImGui::IsKeyDown(ImGuiKey_GamepadR1) && !ImGui::IsKeyDown(ImGuiKey_Q) &&
                 !ImGui::IsKeyDown(ImGuiKey_E);
    if (!free || !armed || left == right) return;
    const int next = static_cast<int>(active) + (right ? 1 : -1);
    if (next < 0 || next > static_cast<int>(Tab::Mods)) return;
    static const char* const names[5] = {"tab.play", "tab.settings", "tab.controls", "tab.files",
                                         "tab.mods"};
    if (next == static_cast<int>(Tab::Mods)) {
        if (!kModsOffered) {
            mods_asked = true;   // the page and the focus stay
            return;
        }
        if (!m->mods) return;
    }
    go(m, static_cast<Tab>(next));
    restore = names[next];
}

float Launcher::Impl::footer_height(const LauncherModel* m) const {
    if (netplay_view(m->view)) return -1.0f;
    return m->view == LNG_VIEW_DASHBOARD && section == Section::Local ? kLocalFooterHeight
                                                                     : kFooterHeight;
}

void Launcher::Impl::footer(LauncherModel* m, const LauncherTheme& th) {
    // A window of its own: with Back in the launcher's window, Down from a tab
    // would always pick it over anything inside the page's panels.
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("sala_foot", ImVec2(0.0f, footer_height(m) - 10.0f),
                      ImGuiChildFlags_NavFlattened | ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    measure_column();
    const float top = 2.0f;
    const bool home = m->view == LNG_VIEW_DASHBOARD && section == Section::Home;
    if (!home) {
        ImGui::SetCursorPos(ImVec2(column_x + 4.0f, top));
        focus_before("foot.back");
        ImGui::BeginDisabled(preparing());
        if (ImGui::Button(tr("< Back", "< Volver"), ImVec2(130.0f, 38.0f))) go_back(m);
        ImGui::EndDisabled();
    }
    ImGui::SetCursorPos(ImVec2(column_x + column_w - 4.0f, top + 19.0f));
    controls::draw_hints(th, small_font ? small_font : ImGui::GetFont(), nav_device,
                         ImGui::GetCursorScreenPos());
    ImGui::EndChild();
    mods_notice(th);   // here so that it can open over any of the pages
    moves.end();       // the footer is the last thing these pages draw
}

// ---- pages ----------------------------------------------------------------------

int Launcher::Impl::body(LauncherModel* m, const LauncherTheme& th) {
    if (netplay_view(m->view)) return 0;
    moves.page(static_cast<int>(m->view) * 16 + static_cast<int>(section));
    const bool ours = m->view == LNG_VIEW_DASHBOARD || m->view == LNG_VIEW_SETTINGS;
    if (!ours) return 0;   // Controller and Mods: the stock pages

    // --open-local: the game was just prepared; go on to Local play with the ROM
    // the launcher remembered (it is accepted a few frames after the start).
    if (open_local_pending && section == Section::Home && m->view == LNG_VIEW_DASHBOARD) {
        if (playable(m)) {
            open_local_pending = false;
            show_local(m, "local.players");
        } else if (++open_local_frames > 300) {
            open_local_pending = false;   // no ROM to go on with: stay on Home
        }
    }

    // Another window is preparing in this folder: say so, on the Prepare page.
    if (setup.busy && !busy_asked) {
        busy_asked = true;
        busy_other = true;
        enter_prepare(m);
    }

    measure_column();
    // The page is drawn straight into the launcher's body, narrowed to the
    // column. A child window of its own would sit two levels down, and Dear
    // ImGui's directional navigation only weighs the first level: arrows and
    // the D-pad would skip the page for the footer.
    constexpr float kMargin = 6.0f;   // room for the focus ring
    ImGuiWindow* page = ImGui::GetCurrentWindow();
    const float work_max = page->WorkRect.Max.x;
    const float region_max = page->ContentRegionRect.Max.x;
    const float indent = std::max(column_x - ImGui::GetCursorPosX(), 0.0f) + kMargin;
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
    ImGui::Indent(indent);
    const float right = ImGui::GetCursorScreenPos().x + column_w - kMargin * 2.0f;
    page->WorkRect.Max.x = page->ContentRegionRect.Max.x = right;

    if (m->view == LNG_VIEW_SETTINGS) {
        settings(m, th);
    } else if (section == Section::Home) {
        home(m, th);
    } else if (section == Section::Local) {
        local_page(m, th);
    } else if (section == Section::Files) {
        file_page(m, th);
    } else if (section == Section::Controls) {
        controls_page(m, th);
    } else if (section == Section::GameFiles) {
        game_files(m, th);
    } else if (section == Section::Prepare) {
        prepare_page(m, th);
    } else {
        static const char* const panels[] = {"game", nullptr};
        stock_page(m, th, tr("Game files", "Archivos del juego"), panels);
    }
    confirm_dialog(m, th);
    page->WorkRect.Max.x = work_max;
    page->ContentRegionRect.Max.x = region_max;
    ImGui::Unindent(indent);
    return 1;
}

void Launcher::Impl::home(LauncherModel* m, const LauncherTheme& th) {
    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    heading(th, tr("How do you want to play?", "¿Cómo quieres jugar?"));
    ImGui::Dummy(ImVec2(0.0f, 10.0f));

    const float width = ImGui::GetContentRegionAvail().x;
    const float gap = 18.0f;
    const bool row = width >= 640.0f;
    const float card_w = row ? (width - gap * 2.0f) / 3.0f : width;
    const float height = row ? std::clamp(width * 0.23f, 236.0f, 300.0f) : 120.0f;
    const ImVec2 size(card_w, height);

    const char* soon = tr("Coming Soon", "Muy pronto");
    if (card(th, "card.play", Icon::Four, 0, tr("Single player", "Un jugador"),
             tr("Select a save file", "Elige un archivo de partida"),
             single_offered() ? nullptr : soon, size, single_offered())) {
        if (!playable(m)) {
            need_game_files(m);
        } else if (setup.fixed_slot >= 0) {
            start(m, Pick::Slot, setup.fixed_slot);
        } else {
            files(m).reload();
            notice.clear();
            section = Section::Files;
        }
    }
    if (row) ImGui::SameLine(0.0f, gap);
    const bool local_offered = setup.fixed_slot < 0;   // --slot is one player
    if (card(th, "card.local", Icon::Nine, 0, tr("Local play", "Multijugador local"),
             local_offered
                 ? tr("2\xE2\x80\x93" "4 players on this PC", "De 2 a 4 jugadores en este PC")
                 : tr("Not available with --slot", "No disponible con --slot"),
             nullptr, size, local_offered)) {
        if (!playable(m)) need_game_files(m);
        else show_local(m, "local.players");
    }
    if (row) ImGui::SameLine(0.0f, gap);
    const bool online = kOnlineOffered && m->netplay_supported;
    if (card(th, "card.netplay", Icon::Four, 1, "Netplay",
             !kOnlineOffered || m->netplay_supported
                 ? tr("Host or join a room", "Crea una sala o únete a una")
                 : tr("Not in this build", "No incluido en esta compilación"),
             kOnlineOffered ? nullptr : soon, size, online)) {
        result.pick = Pick::None;
        launcher_model_set_view(m, LNG_VIEW_NETPLAY_MODE);
    }
}

// ---- local play -----------------------------------------------------------------

// A seat's colour, whoever sits there: P1 green, P2 red, P3 blue, P4 purple.
LngColor seat_colour(int seat, bool light) {
    static const LngColor kDark[4] = {rgb(104, 214, 134), rgb(242, 112, 104),
                                      rgb(110, 172, 248), rgb(196, 138, 244)};
    static const LngColor kLight[4] = {rgb(28, 122, 62), rgb(188, 42, 42), rgb(34, 92, 188),
                                       rgb(120, 52, 176)};
    return (light ? kLight : kDark)[seat & 3];
}

// A device's indicator in its player's row: its drawing, quiet at rest, and on a
// green badge while it sends input, so that shape and brightness change as well as
// the colour.
void device_icon(ImDrawList* draw, const LauncherTheme& th, ImVec2 at, ImVec2 size,
                 bool keyboard, bool lit) {
    if (lit) draw->AddRectFilled(at, ImVec2(at.x + size.x, at.y + size.y), u32(th.good), 6.0f);
    const ImU32 ink = u32(lit ? th.panel : th.text_muted);
    const ImU32 under = u32(lit ? th.good : th.panel);   // what shows through the drawing
    const ImVec2 c(at.x + size.x * 0.5f, at.y + size.y * 0.5f);
    const auto box = [&](float x, float y, float w, float h, ImU32 colour, float round = 0.0f) {
        draw->AddRectFilled(ImVec2(c.x + x, c.y + y), ImVec2(c.x + x + w, c.y + y + h), colour,
                            round);
    };
    if (keyboard) {
        box(-14.0f, -8.0f, 28.0f, 16.0f, ink, 3.0f);
        for (int i = 0; i < 6; ++i) box(-11.0f + i * 4.0f, -5.0f, 2.0f, 2.5f, under);
        for (int i = 0; i < 5; ++i) box(-9.0f + i * 4.0f, -1.0f, 2.0f, 2.5f, under);
        box(-8.0f, 3.5f, 16.0f, 2.0f, under);
        return;
    }
    box(-12.0f, -7.0f, 24.0f, 10.0f, ink, 5.0f);
    draw->AddCircleFilled(ImVec2(c.x - 8.5f, c.y + 2.5f), 5.5f, ink);
    draw->AddCircleFilled(ImVec2(c.x + 8.5f, c.y + 2.5f), 5.5f, ink);
    box(-9.0f, -3.0f, 8.0f, 2.5f, under);       // the d-pad
    box(-6.25f, -5.75f, 2.5f, 8.0f, under);
    draw->AddCircleFilled(ImVec2(c.x + 4.5f, c.y - 0.5f), 1.7f, under);
    draw->AddCircleFilled(ImVec2(c.x + 8.0f, c.y - 3.5f), 1.7f, under);
}

// The controller as a card or its list names it. It is chosen by name, never by
// SDL's device order.
static std::string pad_label(const std::vector<LocalPad>& pads, int index) {
    if (index == kNoPad) return tr("No controller", "Sin mando");
    const std::string text = tr("Controller ", "Mando ") + std::to_string(index + 1);
    return index < static_cast<int>(pads.size())
               ? text + "  " + pads[index].name
               : text + tr("  (not connected)", "  (no conectado)");
}

// One player's card: the seat and its Link, the save or guest, the controller,
// the keyboard, what those devices are sending and the button that identifies
// the controller. A seat that plays has its Link walking, whatever its devices
// are doing. A seat beyond the number of players has it standing, is dimmed and
// holds nothing the keys or a pad can reach.
void Launcher::Impl::player_card(const LauncherTheme& th, const Seats& seats, int p, ImVec2 at,
                                 ImVec2 size) {
    SlotPanel& panel = *this->panel;
    LocalPlan& plan = panel.local();
    const auto& slots = panel.slots();
    const std::vector<LocalPad>& pads = seats.pads;
    const bool light = prefs.theme == ui::Theme::Light;
    ImFont* strong = strong_font ? strong_font : ImGui::GetFont();
    ImFont* big = card_font ? card_font : ImGui::GetFont();
    ImFont* small = small_font ? small_font : ImGui::GetFont();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const bool playing = p < plan.players;
    const bool connected =
        playing && plan.pad[p] >= 0 && plan.pad[p] < static_cast<int>(pads.size());
    const bool has_keys = playing && plan.keyboard == p;
    // One button only: it confirms nothing, goes nowhere and changes no tab, so
    // it can be held to find the card of the pad in hand.
    const bool pressed =
        connected && panel.pad_held(pads[plan.pad[p]], SDL_CONTROLLER_BUTTON_BACK);

    ImGui::PushID(p);
    if (!playing) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * 0.42f);
    const LngColor colour = seat_colour(p, light);
    const ImVec2 end(at.x + size.x, at.y + size.y);
    draw->AddRectFilled(at, end, u32(th.panel), th.radius_lg);
    if (light) draw->AddRect(at, end, u32(th.border), th.radius_lg);
    // The colour is the top of the card's own shape, so that both share their
    // corners. A strip drawn by itself would be rounded less, and stick out.
    constexpr float kStrip = 6.0f;
    draw->PushClipRect(at, ImVec2(end.x, at.y + kStrip), true);
    draw->AddRectFilled(at, end, u32(colour), th.radius_lg);
    draw->PopClipRect();
    // Identified: an outline just inside that same shape.
    if (pressed) {
        draw->AddRect(ImVec2(at.x + 1.0f, at.y + 1.0f), ImVec2(end.x - 1.0f, end.y - 1.0f),
                      u32(colour), th.radius_lg - 1.0f, 0, 3.0f);
    }

    const float pad = size.x > 220.0f ? 16.0f : 9.0f;
    const float x = at.x + pad, width = size.x - pad * 2.0f;
    const auto write = [&](ImFont* font, float wx, float wy, const LngColor& c, const char* s) {
        draw->AddText(font, font->FontSize, ImVec2(wx, wy), u32(c), s);
    };
    const auto text_w = [](ImFont* font, const char* s) {
        return font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, s).x;
    };
    // From the bottom: the footer, the keyboard, the two lists; the picture has
    // what is left.
    constexpr float kFoot = 30.0f, kKey = 28.0f, kList = 29.0f, kPad2 = 37.0f, kLabel = 14.0f,
                    kGap = 4.0f, kBottom = 4.0f, kTop = 8.0f;
    const float foot_y = end.y - kBottom - kFoot;
    const float key_y = foot_y - kGap - kKey;
    const float device_y = key_y - kGap - kPad2;
    const float file_y = device_y - kLabel - kGap - kList;
    const float stage_y = at.y + kTop;
    const float stage_h = file_y - kLabel - kGap - stage_y;
    const ImVec2 stage(x, stage_y), stage_end(x + width, stage_y + stage_h);
    draw->AddRectFilled(stage, stage_end, u32(blend(th.panel, th.background, 0.55f)),
                        th.radius_sm);
    // The feet stand above the bottom by the shadow's half height and a margin,
    // so that the shadow stays inside the stage.
    const float shadow_h = std::clamp(std::floor(stage_h * 0.045f), 4.0f, 14.0f);
    const float below = std::max(std::floor(stage_h * 0.035f), 4.0f);
    const float floor_y = stage_end.y - below - shadow_h;
    LngColor floor = colour;
    floor.a = 0.24f;
    draw->PushClipRect(stage, stage_end, true);
    draw->AddEllipseFilled(ImVec2(x + width * 0.5f, floor_y),
                           ImVec2(std::min(width * 0.36f, stage_h * 0.42f), shadow_h),
                           u32(floor));
    sprites.draw(draw, p, ImVec2(x, stage_y + 2.0f),
                 ImVec2(width, floor_y - stage_y - 2.0f), u32(colour),
                 playing, seats.now);
    draw->PopClipRect();
    char seat[4];
    std::snprintf(seat, sizeof(seat), "P%d", p + 1);
    write(big, x + 7.0f, stage_y + 3.0f, colour, seat);

    if (!playing) {
        const char* idle = tr("Not playing", "No juega");
        ImGui::PopStyleVar();   // the words at full strength
        write(small, x + (width - text_w(small, idle)) * 0.5f, device_y + 10.0f, th.text_muted,
              idle);
        ImGui::PopID();
        return;
    }

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        ImVec2(8.0f, (kList - ImGui::GetFontSize()) * 0.5f));
    write(small, x + 2.0f, file_y - kLabel - 4.0f, th.text_muted, tr("Save file", "Partida"));
    const auto file_label = [&](int file, bool full) {
        if (file == kGuestFile) {
            return std::string(full ? tr("Guest (not saved)", "Invitado (no se guarda)")
                                    : tr("Guest", "Invitado"));
        }
        return tr("File ", "Archivo ") + std::to_string(file + 1) + "  " + slots[file].name;
    };
    ImGui::SetCursorScreenPos(ImVec2(x, file_y));
    ImGui::SetNextItemWidth(width);
    if (ImGui::BeginCombo("##file", file_label(plan.file[p], false).c_str())) {
        for (int file = kGuestFile; file < save::kFileCount; ++file) {
            if (file != kGuestFile && !slots[file].used) continue;
            bool taken = false;
            for (int q = 0; q < plan.players; ++q) {
                taken |= q != p && file != kGuestFile && plan.file[q] == file;
            }
            ImGui::BeginDisabled(taken);
            if (ImGui::Selectable(file_label(file, true).c_str(), plan.file[p] == file)) {
                plan.file[p] = file;
            }
            ImGui::EndDisabled();
        }
        ImGui::EndCombo();
    }
    ImGui::PopStyleVar();

    // Closed, the controller shows as its number over its name.
    write(small, x + 2.0f, device_y - kLabel - 4.0f, th.text_muted, tr("Device", "Dispositivo"));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        ImVec2(8.0f, (kPad2 - ImGui::GetFontSize()) * 0.5f));
    ImGui::SetCursorScreenPos(ImVec2(x, device_y));
    ImGui::SetNextItemWidth(width);
    const ImVec2 box(x, device_y);
    const bool open = ImGui::BeginCombo("##pad", "");
    {
        const bool none = plan.pad[p] == kNoPad;
        const std::string first =
            none ? std::string(tr("No controller", "Sin mando"))
                 : tr("Controller ", "Mando ") + std::to_string(plan.pad[p] + 1);
        const char* second = none ? nullptr
                             : connected ? pads[plan.pad[p]].name.c_str()
                                         : tr("Not connected", "Sin conectar");
        // Short of the list's arrow.
        const ImVec4 clip(box.x, box.y, box.x + width - kPad2 + 4.0f, box.y + kPad2);
        ImFont* plain = ImGui::GetFont();
        const float top = second ? box.y + 3.0f : box.y + (kPad2 - plain->FontSize) * 0.5f;
        draw->AddText(plain, plain->FontSize, ImVec2(box.x + 8.0f, top),
                      u32(connected ? th.text : th.text_muted), first.c_str(), nullptr, 0.0f,
                      &clip);
        if (second) {
            draw->AddText(small, small->FontSize,
                          ImVec2(box.x + 8.0f, box.y + kPad2 - small->FontSize - 3.0f),
                          u32(th.text_muted), second, nullptr, 0.0f, &clip);
        }
    }
    if (open) {
        for (int index = kNoPad; index < static_cast<int>(pads.size()); ++index) {
            if (!ImGui::Selectable(pad_label(pads, index).c_str(), plan.pad[p] == index)) continue;
            // Taking another player's controller swaps the two.
            for (int q = 0; q < kLocalMaxPlayers; ++q) {
                if (q != p && index != kNoPad && plan.pad[q] == index) plan.pad[q] = plan.pad[p];
            }
            plan.pad[p] = index;
        }
        ImGui::EndCombo();
    }
    ImGui::PopStyleVar();

    ImGui::SetCursorScreenPos(ImVec2(x, key_y));
    if (pill(th, "local.keyboard", tr("Keyboard", "Teclado"), has_keys, width, kKey)) {
        plan.keyboard = has_keys ? -1 : p;
    }

    // The footer. Without a device that can move this player, what to do; else
    // what its devices are sending (not controls) and the button of its pad.
    if (!connected && plan.keyboard != p) {
        const char* what = tr("Connect a controller or assign the keyboard",
                              "Conecta un mando o asigna el teclado");
        const float tall =
            small->CalcTextSizeA(small->FontSize, FLT_MAX, width, what).y;
        draw->AddText(small, small->FontSize,
                      ImVec2(x, foot_y + std::max((kFoot - tall) * 0.5f, 0.0f)), u32(th.warn),
                      what, nullptr, width);
    } else {
        constexpr ImVec2 kIcon(34.0f, 23.0f);
        ImVec2 spot(x, foot_y + (kFoot - kIcon.y) * 0.5f);
        if (plan.pad[p] != kNoPad) {
            const bool pad_lit =
                connected &&
                activity.pad(pads[plan.pad[p]].instance,
                             SDL_GameControllerFromInstanceID(pads[plan.pad[p]].instance),
                             seats.now);
            device_icon(draw, th, spot, kIcon, false, pad_lit);
            spot.x += kIcon.x + 3.0f;
        }
        if (plan.keyboard == p) {
            device_icon(draw, th, spot, kIcon, true, seats.key_lit);
            spot.x += kIcon.x + 3.0f;
        }
        if (connected) {
            const char* button = controls::identify_button(pads[plan.pad[p]].type);
            const float chip =
                std::max(text_w(strong, button) + 16.0f, 30.0f);
            const char* note = pressed ? tr("pressed", "pulsado") : tr("identify", "identificar");
            const float note_w = text_w(small, note);
            // The word goes where it fits beside the chip.
            const bool noted = spot.x + 6.0f + chip + 5.0f + note_w <= x + width;
            const float right = x + width - (noted ? note_w + 5.0f : 0.0f);
            const ImVec2 a(right - chip, foot_y + (kFoot - 24.0f) * 0.5f), b(right, a.y + 24.0f);
            if (pressed) draw->AddRectFilled(a, b, u32(colour), 12.0f);
            else draw->AddRect(a, b, u32(th.text_muted), 12.0f, 0, 1.5f);
            write(strong, a.x + (chip - text_w(strong, button)) * 0.5f,
                  a.y + (24.0f - strong->FontSize) * 0.5f, pressed ? th.panel : th.text, button);
            if (noted) {
                write(small, right + 5.0f, foot_y + (kFoot - small->FontSize) * 0.5f,
                      th.text_muted, note);
            }
        }
    }
    ImGui::PopID();
}

// One card for each of the four seats, side by side. The start of the game is at
// the bottom, beside what stands in its way.
void Launcher::Impl::local_page(LauncherModel* m, const LauncherTheme& th) {
    SlotPanel& panel = files(m);
    LocalPlan& plan = panel.local();
    const auto& slots = panel.slots();
    const std::vector<LocalPad> pads = local_pads();
    ImFont* strong = strong_font ? strong_font : ImGui::GetFont();
    ImFont* small = small_font ? small_font : ImGui::GetFont();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x;
    const float page_h = ImGui::GetContentRegionAvail().y;
    const auto write = [&](ImFont* font, float x, float y, const LngColor& c, const char* s) {
        draw->AddText(font, font->FontSize, ImVec2(x, y), u32(c), s);
    };
    // Tight, so that the cards and the start fit the smallest window.
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 4.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 6.0f));

    // The cards take the height the rest leaves, up to a size; on a tall window
    // the whole page stands in the middle.
    constexpr float kHead = 36.0f, kBar = 36.0f, kBetween = 4.0f;
    const float options_h = ImGui::GetFrameHeight();
    const float around = kHead + options_h + kBar + kBetween * 3.0f + 4.0f * 4.0f;
    const float gap = width > 900.0f ? 18.0f : 10.0f;
    const float card_w = (width - gap * 3.0f) / 4.0f;
    const float card_h = std::clamp(page_h - around, 270.0f, 580.0f);
    const float spare = std::max(page_h - around - card_h, 0.0f);
    const float air = std::floor(std::min(spare / 3.0f, 16.0f));   // above and below the cards
    if (spare - air * 2.0f > 1.0f) {
        ImGui::Dummy(ImVec2(0.0f, std::floor((spare - air * 2.0f) * 0.4f)));
    }

    // The title and how many play, on one line.
    constexpr float kCount = 52.0f, kCountGap = 8.0f;
    const ImVec2 head = ImGui::GetCursorScreenPos();
    text(title_font, th.text, tr("Local play", "Multijugador local"));
    const char* how_many = tr("Players", "Jugadores");
    float x = head.x + width - 3.0f * kCount - 2.0f * kCountGap;
    write(strong, x - 14.0f - strong->CalcTextSizeA(strong->FontSize, FLT_MAX, 0.0f, how_many).x,
          head.y + (kHead - strong->FontSize) * 0.5f, th.text_muted, how_many);
    for (int n = 2; n <= kLocalMaxPlayers; ++n, x += kCount + kCountGap) {
        char name[16], label[4];
        std::snprintf(name, sizeof(name), "local.n%d", n);
        std::snprintf(label, sizeof(label), "%d", n);
        ImGui::SetCursorScreenPos(ImVec2(x, head.y));
        if (plan.players == n) focus_before("local.players");
        if (pill(th, name, label, plan.players == n, kCount, 36.0f)) plan.players = n;
    }
    ImGui::SetCursorScreenPos(head);
    ImGui::Dummy(ImVec2(width, kHead + kBetween + air - 4.0f));
    if (plan.keyboard >= plan.players) plan.keyboard = -1;

    // The keys the game reads, as keybinds.ini gives them to the launcher.
    const char* keys_bound[controls::kInputs];
    for (int b = 0; b < controls::kInputs; ++b) keys_bound[b] = m->binds[0][b];
    activity.watch(keys_bound, controls::kInputs);
    Seats seats{pads};
    seats.now = SDL_GetTicks64();
    seats.key_lit = activity.keyboard(SDL_GetKeyboardState(nullptr), seats.now);
    const ImVec2 cards = ImGui::GetCursorScreenPos();
    for (int p = 0; p < kLocalMaxPlayers; ++p) {
        player_card(th, seats, p, ImVec2(std::floor(cards.x + p * (card_w + gap)), cards.y),
                    ImVec2(std::floor(card_w), card_h));
    }
    ImGui::SetCursorScreenPos(cards);
    ImGui::Dummy(ImVec2(width, card_h + kBetween + air - 4.0f));
    // Left to its own pace, the launcher would show each step early or late. As a
    // change comes near, it draws at the display's rate; not while minimized,
    // where nothing holds it back.
    const std::uint64_t change = sprites.until_change(seats.now);
    if (change && change <= 34) {
        SDL_Window* window = SDL_GL_GetCurrentWindow();
        if (window && !(SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)) motion::wake_loop();
    }

    // The picture: both choices are two-way, so the entry is the bool itself.
    const char* help = nullptr;
    const auto picture_choice = [&](const char* id, const char* label, float at_x, float to_x,
                                    const char* const (&items)[2], bool& value,
                                    const char* about) {
        const float y = ImGui::GetCursorScreenPos().y;
        write(small, at_x, y + (ImGui::GetFrameHeight() - small->FontSize) * 0.5f,
              th.text_muted, label);
        const float from =
            at_x + small->CalcTextSizeA(small->FontSize, FLT_MAX, 0.0f, label).x + 10.0f;
        ImGui::SetCursorScreenPos(ImVec2(from, y));
        ImGui::SetNextItemWidth(to_x - from);
        int chosen = value ? 1 : 0;
        if (ImGui::Combo(id, &chosen, items, 2)) value = chosen == 1;
        if (ImGui::IsItemHovered() ||
            (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)) {
            help = about;
        }
    };
    const ImVec2 options = ImGui::GetCursorScreenPos();
    const char* const image_sizes[] = {tr("Fit to the window", "Ajustar a la ventana"),
                                       tr("Whole-number scale", "Escala entera")};
    picture_choice(
        "##image", tr("Image", "Imagen"), options.x + 2.0f, options.x + width * 0.5f - 10.0f,
        image_sizes, plan.integer_scale,
        plan.integer_scale
            ? tr("Every pixel the same size, with larger borders. Color and fullscreen are in "
                 "Settings.",
                 "Todos los píxeles iguales, con bordes mayores. Color y pantalla completa: en "
                 "Ajustes.")
            : tr("As large as possible, without stretching or cropping. Color and fullscreen are "
                 "in Settings.",
                 "Lo más grande posible, sin deformar ni recortar. Color y pantalla completa: en "
                 "Ajustes."));
    ImGui::SetCursorScreenPos(options);
    const char* const aspect_ratios[] = {"3:2 (original)",
                                         tr("16:9 (experimental)", "16:9 (experimental)")};
    picture_choice(
        "##aspect", tr("Aspect ratio", "Proporción"), options.x + width * 0.5f + 6.0f,
        options.x + width, aspect_ratios, plan.wide,
        plan.wide ? tr("16:9 shows more of the stage. Some screens stay 3:2 with bands; an object "
                       "may appear late on the left.",
                       "16:9 muestra más escenario. Algunas pantallas siguen en 3:2 con bandas; "
                       "un objeto puede aparecer tarde por la izquierda.")
                  : tr("3:2 is the original picture.", "3:2 es la imagen original."));

    // Start, the files, and whatever the player should know before starting. A
    // player without a device is told so on their own card.
    std::string status;
    LngColor ink = th.warn;
    const auto add = [&](const std::string& line) {
        status += status.empty() ? line : "\n" + line;
    };
    // A .sav that cannot be read leaves every player a guest, and the session
    // would end with an error; the files page says why.
    const bool folder_ok = panel.folder_problem().empty();
    const bool valid = !panel.broken() && folder_ok && valid_local_plan(plan, slots);
    if (panel.broken()) {
        add(tr("The save file cannot be read, so local play cannot start.",
               "El guardado no se puede leer: el juego local no puede empezar."));
    }
    // Progress would be lost from the first minute: say where and why, before.
    if (!folder_ok) {
        add(tr("Progress cannot be saved: ", "No se puede guardar el progreso: ") +
            panel.folder_problem());
    }
    // Measured 19 Nov 2026 (docs/DESIGN.md section 11): four GBAs in 16:9 need
    // about as much time per frame as the GBA gives.
    if (plan.wide && plan.players == 4) {
        add(tr("4 players in 16:9 may run below full speed.",
               "4 jugadores en 16:9 pueden ir por debajo de la velocidad completa."));
    }
    if (status.empty()) {
        ink = th.text_muted;
        add(help ? help
                 : tr("To see whose a controller is, hold the button its card shows. A "
                      "guest's progress is not saved.",
                      "Para saber de quién es un mando, mantén el botón que muestra su "
                      "tarjeta. Lo de un invitado no se guarda."));
    }

    constexpr float kStart = 150.0f, kFiles = 130.0f, kGap = 8.0f;
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
    const ImVec2 bar = ImGui::GetCursorScreenPos();
    focus_before("local.start");
    ImGui::BeginDisabled(!valid);
    ImGui::PushStyleColor(ImGuiCol_Button, vec(th.accent));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, vec(th.accent));
    ImGui::PushStyleColor(ImGuiCol_Text, vec(th.accent_text));
    const bool begin = ImGui::Button(tr("Start", "Empezar"), ImVec2(kStart, kBar));
    ImGui::PopStyleColor(3);
    ImGui::EndDisabled();
    float after = bar.x + kStart + kGap;
    bool to_files = false;
    // Without the single-player card this is the way to the files.
    if (!kSinglePlayerOffered) {
        ImGui::SetCursorScreenPos(ImVec2(after, bar.y));
        focus_before("local.files");
        to_files = ImGui::Button(tr("Save files", "Partidas"), ImVec2(kFiles, kBar));
        after += kFiles + kGap;
    }
    const float room = bar.x + width - after - 6.0f;
    const float tall =
        small->CalcTextSizeA(small->FontSize, FLT_MAX, room, status.c_str()).y;
    draw->AddText(small, small->FontSize,
                  ImVec2(after + 6.0f, bar.y + std::max((kBar - tall) * 0.5f, 0.0f)), u32(ink),
                  status.c_str(), nullptr, room);
    ImGui::SetCursorScreenPos(bar);
    ImGui::Dummy(ImVec2(width, std::max(kBar, tall)));
    ImGui::PopStyleVar(2);

    if (begin) {
        result.local = plan;
        start(m, Pick::Local, -1);
    } else if (to_files) {
        panel.reload();
        notice.clear();
        section = Section::Files;
        files_from_local = true;
    }
}

void Launcher::Impl::file_page(LauncherModel* m, const LauncherTheme& th) {
    const bool play = single_offered();
    heading(th, play ? tr("Choose a file", "Elige un archivo")
                     : tr("Save files", "Partidas guardadas"));
    if (!play) {
        text(nullptr, th.text_muted,
             tr("Create, rename and erase the files local play uses.",
                "Crea, renombra y borra las partidas del multijugador local."));
    }
    const int slot = files(m).draw_files(play);
    if (slot >= 0 && slot < save::kSlotCount) start(m, Pick::Slot, slot);
}

void Launcher::Impl::stock_page(LauncherModel* m, const LauncherTheme& th, const char* title,
                                const char* const* panels) {
    heading(th, title);
    for (; *panels; ++panels) {
        const LauncherPanel* p = launcher_panel_find(*panels);
        if (p && launcher_panel_available(p, m)) p->draw(m, &th);
    }
}

// The ROM the game needs, what became of the one chosen, and the way on to
// local play.
void Launcher::Impl::game_files(LauncherModel* m, const LauncherTheme& th) {
    const std::string rom = m->rom_present ? m->rom_full : "";
    const bool accepted = launcher_model_rom_verified(m);
    const bool ready = playable(m);
    // A file just chosen and accepted: the next press goes on.
    if (rom_page_seen && rom != shown_rom) {
        details_copied = false;
        if (ready) restore = "files.continue";
    }
    rom_page_seen = true;
    shown_rom = rom;
    if (ready) notice.clear();
    // Option B: the accepted ROM leads straight to the preparation, in this window.
    if (prepare_mode() && ready && accepted && !preparing() && !prepared() &&
        setup.fixed_slot < 0 && restore == "files.continue") {
        enter_prepare(m);
        return;
    }

    heading(th, tr("Game files", "Archivos del juego"));
    text(nullptr, th.text_muted,
         m->has_bios
             ? tr("You need the game ROM and your GBA BIOS.",
                  "Hacen falta la ROM del juego y tu BIOS de GBA.")
             : tr("All you need is the game ROM. No BIOS file is asked for.",
                  "Solo hace falta la ROM del juego. No se pide ningún archivo de BIOS."));

    ImFont* strong = strong_font ? strong_font : ImGui::GetFont();
    ImFont* small = small_font ? small_font : ImGui::GetFont();
    ImFont* plain = ImGui::GetFont();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x;
    constexpr float kPad = 16.0f, kLine = 5.0f, kButton = 38.0f;
    const float wrap = width - kPad * 2.0f;
    const auto tall = [&](ImFont* font, const char* s) {
        return font->CalcTextSizeA(font->FontSize, FLT_MAX, wrap, s).y;
    };
    // One wrapped paragraph at `at`, which moves below it.
    const auto write = [&](ImFont* font, ImVec2& at, const LngColor& c, const char* s) {
        draw->AddText(font, font->FontSize, at, u32(c), s, nullptr, wrap);
        at.y += tall(font, s) + kLine;
    };
    const auto box = [&](ImVec2 at, float height, const LngColor& edge) {
        const ImVec2 end(at.x + width, at.y + height);
        draw->AddRectFilled(at, end, u32(th.panel), th.radius_sm);
        draw->AddRect(at, end, u32(edge), th.radius_sm, 0, 1.5f);
    };

    // ---- what is needed ------------------------------------------------------
    {
        const char* name = "The Legend of Zelda: A Link to the Past & Four Swords";
        const char* kind =
            tr("Game Boy Advance, USA version (code AZLE), as an unzipped .gba file.",
               "Game Boy Advance, versión de EE. UU. (código AZLE), en un .gba sin comprimir.");
        std::string check = tr("Use a copy of your own cartridge.  SHA-1 ",
                               "Usa una copia de tu propio cartucho.  SHA-1 ");
        check += setup.rom_sha1;
        const float height = tall(strong, name) + tall(plain, kind) +
                             tall(small, check.c_str()) + kLine * 2.0f + kPad * 1.5f;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        box(at, height, th.border);
        ImVec2 pen(at.x + kPad, at.y + kPad * 0.75f);
        write(strong, pen, th.text, name);
        write(plain, pen, th.text, kind);
        write(small, pen, th.text_muted, check.c_str());
        ImGui::Dummy(ImVec2(width, height));
    }

    // ---- the chosen file -----------------------------------------------------
    bool browse = false;
    {
        const char* title = nullptr;
        std::string detail;
        const bool rejected = m->rom_present && !accepted;
        if (!m->rom_present) {
            title = tr("No ROM chosen yet", "Todavía no has elegido la ROM");
            detail = tr("Choose the .gba file on this PC.", "Elige el archivo .gba en este PC.");
        } else if (accepted) {
            title = tr("ROM accepted", "ROM aceptada");
            detail = m->rom_file;
        } else {
            title = tr("ROM not accepted", "ROM no aceptada");
            detail = m->rom_file;
            detail += "\n";
            if (m->rom_verdict == LNG_ROM_ARCHIVE) {
                detail += tr("It is a compressed archive. Extract it, then choose the .gba file "
                             "inside.",
                             "Es un archivo comprimido. Descomprímelo y elige el .gba que "
                             "contiene.");
            } else if (m->rom_verdict == LNG_ROM_UNREADABLE) {
                detail += tr("The file could not be read: it may have been moved or deleted, or "
                             "be empty.",
                             "No se pudo leer: puede que se haya movido o borrado, o que esté "
                             "vacío.");
            } else {
                detail += tr("It does not match the ROM needed: it may be another game, region or "
                             "revision, a modified or translated version, or a bad copy.",
                             "No coincide con la ROM necesaria: puede ser otro juego, región o "
                             "revisión, una versión modificada o traducida, o una mala copia.");
            }
        }
        const LngColor& state = accepted ? th.good : rejected ? th.warn : th.text_muted;
        constexpr float kMark = 30.0f;
        const float height = std::max(tall(strong, title), 22.0f) + tall(plain, detail.c_str()) +
                             kLine * 2.0f + kButton + kPad * 1.5f;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        box(at, height, accepted || rejected ? state : th.border);
        // A tick, an exclamation mark or an empty ring: not the colour alone.
        ImVec2 pen(at.x + kPad, at.y + kPad * 0.75f);
        const ImVec2 c(pen.x + 10.0f, pen.y + 10.0f);
        if (accepted) {
            draw->AddCircleFilled(c, 11.0f, u32(state));
            const ImVec2 tick[3] = {ImVec2(c.x - 5.0f, c.y), ImVec2(c.x - 1.5f, c.y + 4.0f),
                                    ImVec2(c.x + 5.5f, c.y - 4.0f)};
            draw->AddPolyline(tick, 3, u32(th.panel), 0, 3.0f);
        } else if (rejected) {
            draw->AddCircleFilled(c, 11.0f, u32(state));
            draw->AddRectFilled(ImVec2(c.x - 1.5f, c.y - 6.5f), ImVec2(c.x + 1.5f, c.y + 1.5f),
                                u32(th.panel));
            draw->AddRectFilled(ImVec2(c.x - 1.5f, c.y + 3.5f), ImVec2(c.x + 1.5f, c.y + 6.5f),
                                u32(th.panel));
        } else {
            draw->AddCircle(c, 10.0f, u32(state), 0, 2.0f);
        }
        draw->AddText(strong, strong->FontSize,
                      ImVec2(pen.x + kMark, c.y - strong->FontSize * 0.5f),
                      u32(accepted || rejected ? state : th.text), title);
        pen.y += std::max(tall(strong, title), 22.0f) + kLine;
        write(plain, pen, th.text, detail.c_str());

        ImGui::SetCursorScreenPos(ImVec2(pen.x, pen.y + kLine * 0.5f));
        focus_before("files.browse");
        browse = ImGui::Button(m->rom_present
                                   ? tr("Choose another ROM...###browse", "Elegir otra ROM...###browse")
                                   : tr("Choose ROM...###browse", "Elegir ROM...###browse"),
                               ImVec2(230.0f, kButton));
        if (rejected) {
            ImGui::SameLine(0.0f, 10.0f);
            if (ImGui::Button(details_copied ? tr("Details copied###copy", "Datos copiados###copy")
                                             : tr("Copy details###copy", "Copiar datos###copy"),
                              ImVec2(190.0f, kButton))) {
                char report[2048];
                launcher_model_rom_report(m, report, sizeof(report));
                ImGui::SetClipboardText(report);
                details_copied = true;
            }
        }
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy(ImVec2(width, height));
    }
    if (m->setup_error[0]) {
        ImGui::PushTextWrapPos(0.0f);
        text(nullptr, th.warn, m->setup_error);
        ImGui::PopTextWrapPos();
    }
    // The reference build's BIOS row, as the stock panel draws it.
    if (m->has_bios) {
        const LauncherPanel* system = launcher_panel_find("system");
        if (system && launcher_panel_available(system, m)) system->draw(m, &th);
    }

    // ---- on to local play ----------------------------------------------------
    const bool local_offered = setup.fixed_slot < 0;   // --slot is one player
    const bool can_go_on = ready && local_offered;
    focus_before("files.continue");
    ImGui::BeginDisabled(!can_go_on);
    ImGui::PushStyleColor(ImGuiCol_Button, vec(can_go_on ? th.accent : th.control));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, vec(can_go_on ? th.accent : th.control));
    ImGui::PushStyleColor(ImGuiCol_Text, vec(can_go_on ? th.accent_text : th.text_muted));
    ImGui::PushFont(strong);
    const bool to_prepare = prepare_mode() && !prepared();
    const bool go_on = ImGui::Button(
        to_prepare ? tr("Prepare the game  >###continue", "Preparar el juego  >###continue")
                   : tr("Continue to local multiplayer  >###continue",
                        "Continuar a multijugador local  >###continue"),
        ImVec2(width, 46.0f));
    ImGui::PopFont();
    ImGui::PopStyleColor(3);
    ImGui::EndDisabled();
    if (!local_offered) {
        text(small, th.text_muted,
             tr("Not available with --slot", "No disponible con --slot"));
    } else if (!ready) {
        text(small, th.text_muted,
             accepted ? tr("The GBA BIOS is still missing.", "Falta la BIOS de GBA.")
                      : tr("Available once the ROM is accepted.",
                           "Se activa cuando la ROM es aceptada."));
    }

    // The stock save row names a fixed file: offered only where that is the one
    // the game uses.
    bool original = false;
    if (accepted && m->saves_supported && m->sram_path) {
        std::error_code ec;
        const auto resolved = [&](const std::filesystem::path& p) {
            return std::filesystem::weakly_canonical(std::filesystem::absolute(p, ec), ec);
        };
        if (resolved(m->sram_path) == resolved(setup.save_path(rom)) && !ec) {
            focus_before("files.original");
            original = ImGui::Button(
                tr("Import or clear the save (original panel)###original",
                   "Importar o borrar la partida (panel original, en inglés)###original"));
        }
    }

    if (browse) {
        details_copied = false;
        launcher_backend_browse_rom(m, tr("Choose the game ROM (.gba)",
                                          "Elige la ROM del juego (.gba)"));
    } else if (go_on) {
        show_local(m, "local.players");
    } else if (original) {
        notice.clear();
        section = Section::OriginalFiles;
    }
}

// ---- preparing the game -----------------------------------------------------------

// Option B: the program holds no game. Its tools make it from the player's ROM; this
// page shows the steps and how many of the files are compiled.
void Launcher::Impl::prepare_page(LauncherModel* m, const LauncherTheme& th) {
    using prepare::Stage;
    prepare::Progress p;
    if (job) p = job->progress();
    if (p.stage == Stage::Failed && p.busy) {   // the lock was taken by another window meanwhile
        busy_other = true;
        job.reset();
        p = prepare::Progress();
    }
    const bool running = job && job->running();
    const bool finished = p.stage == Stage::Done;
    const bool failed = p.stage == Stage::Failed;
    const bool cancelled = p.stage == Stage::Cancelled;
    if (!running) cancel_asked = false;
    // A state that came about by itself: the keys and the pad follow it.
    if (p.stage != seen_stage) {
        if (failed || cancelled) restore = "prepare.retry";
        seen_stage = p.stage;
    }
    // Done: the launcher's own PLAY ends this run; main starts the prepared game.
    if (finished && !result.handoff && !handoff_failed) {
        handoff(m);
    }

    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    heading(th, tr("Prepare the game", "Preparar el juego"));
    ImFont* strong = strong_font ? strong_font : ImGui::GetFont();
    ImFont* small = small_font ? small_font : ImGui::GetFont();
    if (busy_other) {
        ImGui::PushTextWrapPos(0.0f);
        text(nullptr, th.warn,
             tr("A preparation is already running in this folder (another Pedestal window). Wait "
                "for it to finish, or close that window, then press Check again.",
                "Ya hay una preparación en curso en esta carpeta (otra ventana de Pedestal). "
                "Espera a que termine, o cierra esa ventana, y pulsa Comprobar de nuevo."));
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0.0f, 10.0f));
        focus_before("prepare.again");
        if (ImGui::Button(tr("Check again###prepare.again", "Comprobar de nuevo###prepare.again"),
                          ImVec2(260.0f, 46.0f))) {
            busy_other = prepare::busy(setup.prepare_root);
            if (!busy_other) {
                if (prepared()) handoff(m);
                else restore = "prepare.start";
            }
        }
        return;
    }
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x;
    constexpr float kPad = 16.0f, kButton = 42.0f;

    ImGui::PushTextWrapPos(0.0f);
    if (!job) {
        text(nullptr, th.text,
             tr("Your ROM was accepted. This program does not contain the game: it is made on "
                "this PC, once, from your own ROM.",
                "Tu ROM fue aceptada. Este programa no contiene el juego: se crea en este PC, "
                "una sola vez, a partir de tu propia ROM."));
        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        text(nullptr, th.text_muted,
             tr("The first time can take several minutes (about 2 to 6, depending on the PC) "
                "and the PC will be busy meanwhile. It needs about 1 GB of free disk space "
                "while it works and keeps about 200 MB afterwards. Your saves are not touched. "
                "Next time this step is skipped.",
                "La primera vez puede tardar varios minutos (de 2 a 6 aproximadamente, según el "
                "PC) y el PC estará ocupado. Necesita cerca de 1 GB libre mientras trabaja y "
                "conserva unos 200 MB después. No se tocan tus partidas. La próxima vez se "
                "omite este paso."));
        if (!setup.prepare_note.empty()) {
            ImGui::Dummy(ImVec2(0.0f, 4.0f));
            text(nullptr, th.warn,
                 tr("The game prepared earlier cannot be used: it was damaged or does not match this "
                    "program. It will be made again.",
                    "El juego preparado antes no se puede usar: estaba dañado o no coincide con este "
                    "programa. Se creará de nuevo."));
            text(small, th.text_muted, setup.prepare_note.c_str());
        }
    } else if (finished) {
        text(nullptr, th.good,
             handoff_failed
                 ? tr("The game is ready, but it could not be started from here. Close this "
                      "program and open it again.",
                      "El juego está listo, pero no pudo iniciarse desde aquí. Cierra este "
                      "programa y ábrelo de nuevo.")
                 : tr("The game is ready. Opening local multiplayer...",
                      "El juego está listo. Abriendo multijugador local..."));
    } else if (failed) {
        text(nullptr, th.warn,
             tr("The preparation stopped. Your saves were not touched. You can try again; what "
                "was already done is kept.",
                "La preparación se detuvo. No se tocaron tus partidas. Puedes reintentar; lo "
                "que ya estaba hecho se conserva."));
    } else if (cancelled) {
        text(nullptr, th.text,
             tr("Preparation cancelled. Your saves were not touched. Trying again continues "
                "where it left off.",
                "Preparación cancelada. No se tocaron tus partidas. Al reintentar continúa donde "
                "se quedó."));
    } else {
        text(nullptr, th.text_muted,
             cancel_asked
                 ? tr("Cancelling...", "Cancelando...")
                 : tr("This can take several minutes. Keep this window open and the PC on; the "
                      "game opens by itself when it is done.",
                      "Puede tardar varios minutos. Deja esta ventana abierta y el PC encendido; "
                      "el juego se abre solo al terminar."));
    }
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0.0f, 8.0f));

    const auto primary = [&](const char* name, const char* label, bool enabled) {
        focus_before(name);
        ImGui::BeginDisabled(!enabled);
        ImGui::PushStyleColor(ImGuiCol_Button, vec(th.accent));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, vec(th.accent));
        ImGui::PushStyleColor(ImGuiCol_Text, vec(th.accent_text));
        ImGui::PushFont(strong);
        const bool hit = ImGui::Button(label, ImVec2(width * 0.62f, 46.0f));
        ImGui::PopFont();
        ImGui::PopStyleColor(3);
        ImGui::EndDisabled();
        return hit;
    };
    if (!job) {
        if (primary("prepare.start", tr("Prepare the game###prepare.start", "Preparar el juego###prepare.start"),
                    true)) {
            start_prepare(m);
        }
    }
    if (!job) ImGui::Dummy(ImVec2(0.0f, 10.0f));

    // ---- the four steps ----
    const char* labels[4] = {tr("Checking the files", "Comprobando los archivos"),
                             tr("Translating the ROM", "Traduciendo la ROM"),
                             tr("Compiling the game", "Compilando el juego"),
                             tr("Linking and finishing", "Enlazando y terminando")};
    const auto index_of = [](Stage s) {
        switch (s) {
            case Stage::Check: return 0;
            case Stage::Translate: return 1;
            case Stage::Compile: return 2;
            case Stage::Link:
            case Stage::Finish: return 3;
            case Stage::Done: return 4;
            default: return -1;
        }
    };
    int current = index_of(p.stage);
    if (failed) current = index_of(p.failed_in);
    if (cancelled || (!job)) current = job ? current : -1;
    const bool compiling_known = p.total > 0;
    constexpr float kRow = 34.0f;
    const float box_h = kRow * 4.0f + kPad * 2.0f + 22.0f + (job ? 4.0f : 0.0f);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 end(at.x + width, at.y + box_h);
    draw->AddRectFilled(at, end, u32(th.panel), th.radius_sm);
    draw->AddRect(at, end, u32(failed ? th.warn : th.border), th.radius_sm, 0, 1.5f);
    for (int i = 0; i < 4; ++i) {
        const float y = at.y + kPad + kRow * static_cast<float>(i);
        const ImVec2 c(at.x + kPad + 11.0f, y + kRow * 0.5f);
        const bool done_i = finished || (current > i);
        const bool active_i = !done_i && current == i && !cancelled;
        const bool bad_i = failed && current == i;
        if (done_i) {
            draw->AddCircleFilled(c, 11.0f, u32(th.good));
            const ImVec2 tick[3] = {ImVec2(c.x - 5.0f, c.y), ImVec2(c.x - 1.5f, c.y + 4.0f),
                                    ImVec2(c.x + 5.5f, c.y - 4.0f)};
            draw->AddPolyline(tick, 3, u32(th.panel), 0, 3.0f);
        } else if (bad_i) {
            draw->AddCircleFilled(c, 11.0f, u32(th.warn));
            draw->AddRectFilled(ImVec2(c.x - 1.5f, c.y - 6.5f), ImVec2(c.x + 1.5f, c.y + 1.5f),
                                u32(th.panel));
            draw->AddRectFilled(ImVec2(c.x - 1.5f, c.y + 3.5f), ImVec2(c.x + 1.5f, c.y + 6.5f),
                                u32(th.panel));
        } else if (active_i) {
            draw->AddCircle(c, 10.0f, u32(th.accent), 0, 3.0f);
            draw->AddCircleFilled(c, 4.0f, u32(th.accent));
        } else {
            draw->AddCircle(c, 10.0f, u32(th.border), 0, 2.0f);
        }
        ImFont* font = active_i || bad_i ? strong : ImGui::GetFont();
        const LngColor& tint = bad_i ? th.warn : (done_i || active_i) ? th.text : th.text_muted;
        draw->AddText(font, font->FontSize, ImVec2(at.x + kPad + 34.0f, c.y - font->FontSize * 0.5f),
                      u32(tint), labels[i]);
        if (i == 2 && (active_i || done_i || (bad_i && compiling_known))) {
            char count[64];
            std::snprintf(count, sizeof(count),
                          compiling_known ? tr("%d of %d files", "%d de %d archivos")
                                          : tr("%d files", "%d archivos"),
                          done_i && compiling_known ? p.total : p.done, p.total);
            const ImVec2 size = strong->CalcTextSizeA(strong->FontSize, FLT_MAX, 0.0f, count);
            draw->AddText(strong, strong->FontSize,
                          ImVec2(end.x - kPad - size.x, c.y - strong->FontSize * 0.5f),
                          u32(th.text), count);
        }
    }
    // The bar: a share of the whole job, the compiling step being nearly all of it.
    float fraction = 0.0f;
    switch (p.stage) {
        case Stage::Translate: fraction = 0.04f; break;
        case Stage::Compile:
            fraction = 0.08f + 0.84f * (p.total > 0 ? static_cast<float>(p.done) / p.total : 0.0f);
            break;
        case Stage::Link: fraction = 0.94f; break;
        case Stage::Finish: fraction = 0.98f; break;
        case Stage::Done: fraction = 1.0f; break;
        default:
            if ((failed || cancelled) && p.total > 0)
                fraction = 0.08f + 0.84f * static_cast<float>(p.done) / p.total;
            break;
    }
    {
        const float y = end.y - kPad - 8.0f;
        const ImVec2 a(at.x + kPad, y), b(end.x - kPad, y + 10.0f);
        draw->AddRectFilled(a, b, u32(th.control), 5.0f);
        if (fraction > 0.0f) {
            draw->AddRectFilled(a, ImVec2(a.x + (b.x - a.x) * std::min(fraction, 1.0f), b.y),
                                u32(failed ? th.warn : th.accent), 5.0f);
        }
    }
    ImGui::Dummy(ImVec2(width, box_h));

    if (job && (running || finished)) {
        const int sec = static_cast<int>(p.seconds);
        char elapsed[64];
        std::snprintf(elapsed, sizeof(elapsed), tr("Time elapsed: %d:%02d", "Tiempo transcurrido: %d:%02d"),
                      sec / 60, sec % 60);
        text(small, th.text_muted, elapsed);
    }
    if (failed) {
        // The tool's own words (English) in the log and in "Copy details"; the page
        // shows the first lines.
        std::string shown = p.error;
        if (shown.size() > 420) shown = shown.substr(0, 420) + "...";
        ImGui::PushTextWrapPos(0.0f);
        text(small, th.warn, shown.c_str());
        text(small, th.text_muted,
             tr("Details: preparar.log next to the program.",
                "Detalles: preparar.log junto al programa."));
        ImGui::PopTextWrapPos();
    }
    ImGui::Dummy(ImVec2(0.0f, 8.0f));

    // ---- the buttons ----
    if (running) {
        focus_before("prepare.cancel");
        ImGui::BeginDisabled(cancel_asked);
        if (ImGui::Button(tr("Cancel###prepare.cancel", "Cancelar###prepare.cancel"), ImVec2(190.0f, kButton))) {
            cancel_asked = true;
            job->cancel();
        }
        ImGui::EndDisabled();
    } else if (failed || cancelled) {
        if (primary("prepare.retry", tr("Try again###prepare.retry", "Reintentar###prepare.retry"), true)) {
            start_prepare(m);
        }
        if (failed) {
            ImGui::SameLine(0.0f, 10.0f);
            if (ImGui::Button(tr("Copy details###prepare.copy", "Copiar datos###prepare.copy"),
                              ImVec2(190.0f, 46.0f))) {
                ImGui::SetClipboardText(p.error.c_str());
            }
        }
    }
}

// A choice among a few, drawn as buttons side by side.
bool Launcher::Impl::pill(const LauncherTheme& th, const char* name, const char* label,
                          bool active, float width, float height) {
    focus_before(name);
    ImGui::PushStyleColor(ImGuiCol_Button, vec(active ? th.accent : th.control));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
                          vec(active ? th.accent : th.control_hovered));
    ImGui::PushStyleColor(ImGuiCol_Text, vec(active ? th.accent_text : th.text));
    ImGui::PushID(name);
    const bool pressed = ImGui::Button(label, ImVec2(width, height));
    ImGui::PopID();
    ImGui::PopStyleColor(3);
    return pressed;
}

// The keyboard picture and, under it, each key beside the GBA control it
// presses. The picture and the column titles stay at the top of the page while the
// list scrolls beneath, so the key of the row in focus is always in sight.
void Launcher::Impl::keyboard_assignments(LauncherModel* m, const LauncherTheme& th, float width) {
    ImFont* small = small_font ? small_font : ImGui::GetFont();
    ImFont* strong = strong_font ? strong_font : ImGui::GetFont();
    // The bindings as the launcher holds them, which are keybinds.ini's.
    const char* binds[controls::kInputs];
    for (int b = 0; b < controls::kInputs; ++b) binds[b] = m->binds[0][b];
    const bool listening = m->capturing && !m->capture_pad && !m->capture_assist &&
                           m->cfg_player == 0;

    ImGuiWindow* page = ImGui::GetCurrentWindow();
    const float view_top = page->InnerClipRect.Min.y;
    constexpr float kCaption = 28.0f, kTitles = 24.0f, kRow = 32.0f, kGap = 5.0f, kMore = 36.0f;
    const float map_h =
        controls::keyboard_height(width, std::max(page->InnerClipRect.GetHeight() * 0.5f, 180.0f));
    const float pinned_h = map_h + kCaption + kTitles;
    const ImVec2 flow = ImGui::GetCursorScreenPos();
    // They stay while the list reaches the bottom of the page and leave with it,
    // so that what follows has the whole page.
    const float list_end = flow.y + pinned_h + ImGui::GetStyle().ItemSpacing.y +
                           controls::kInputs * (kRow + kGap) + kMore + kGap;
    const float pin_y =
        std::max(flow.y, view_top + std::min(0.0f, list_end - page->InnerClipRect.Max.y));
    const float cover = pin_y + pinned_h + 4.0f;
    // Scrolls so that the row at `row_y`, newly in focus, shows under the picture
    // and the picture shows too, also on the way back from what follows the list.
    const auto reveal = [&](float row_y) {
        // How far the picture has left the page with the end of the list.
        const float gone = flow.y < view_top
                               ? std::max(page->InnerClipRect.Max.y - list_end, 0.0f)
                               : 0.0f;
        const float picture_end = std::max(flow.y + gone, view_top) + pinned_h + 4.0f;
        const float up = gone + std::max(picture_end - (row_y + gone), 0.0f);
        if (up > 0.5f) ImGui::SetScrollY(ImGui::GetScrollY() - up);
    };
    // Rows scrolled under the picture must not take the mouse through it.
    ImGui::SetCursorScreenPos(ImVec2(flow.x, pin_y));
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::InvisibleButton("##keyboard_cover", ImVec2(width, pinned_h));
    ImGui::PopItemFlag();
    ImGui::SetCursorScreenPos(flow);
    ImGui::Dummy(ImVec2(width, pinned_h));

    const float second = width * 0.5f;
    int focused = -1, hovered = -1;
    static const int order[controls::kInputs] = {4, 5, 6, 7, 8, 9, 0, 1, 2, 3};
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, kGap));
    for (const int b : order) {
        char id[24], name[16], key[64];
        std::snprintf(id, sizeof(id), "###bind%d", b);
        std::snprintf(name, sizeof(name), "ctl.bind%d", b);
        const bool this_one = listening && m->capture_btn == b;
        focus_before(name);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (this_one) ImGui::PushStyleColor(ImGuiCol_Button, vec(th.accent_dim));
        if (ImGui::Button(id, ImVec2(width, kRow))) {
            m->cfg_player = 0;
            launcher_model_begin_capture(m, b);
        }
        if (this_one) ImGui::PopStyleColor();
        // Not a row the picture lies over.
        if (ImGui::IsItemHovered() && ImGui::GetIO().MousePos.y >= cover) hovered = b;
        if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible) {
            focused = b;
            // Arrows reached a row under the picture: bring it out, once.
            if (bind_in_view != b) reveal(at.y);
            bind_in_view = b;
        }
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const float y = at.y + (kRow - strong->FontSize) * 0.5f;
        const LngColor ink = this_one ? th.accent_text : th.text;
        draw->AddText(strong, strong->FontSize, ImVec2(at.x + 18.0f, y),
                      u32(this_one ? th.accent_text : th.text),
                      this_one ? tr("press a key...", "pulsa una tecla...")
                               : controls::key_text(binds[b], key, sizeof(key)));
        draw->AddText(strong, strong->FontSize, ImVec2(at.x + second + 18.0f, y), u32(ink),
                      controls::control_name(b));
        draw->AddRectFilled(ImVec2(at.x + second, at.y + 7.0f),
                            ImVec2(at.x + second + 1.0f, at.y + kRow - 7.0f), u32(th.border));
    }
    const ImVec2 more_at = ImGui::GetCursorScreenPos();
    focus_before("ctl.more");
    if (ImGui::Button(tr("More keyboard options", "Más opciones del teclado"),
                      ImVec2((width - 10.0f) / 2.0f, kMore))) {
        // The stock page: assign all in turn, restore the defaults.
        launcher_model_open_config(m, 0);
    }
    if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible) {
        if (bind_in_view != controls::kInputs) reveal(more_at.y);
        bind_in_view = controls::kInputs;
    } else if (focused < 0) {
        bind_in_view = -1;
    }
    ImGui::PopStyleVar();
    const ImVec2 after = ImGui::GetCursorScreenPos();

    // Drawn after the rows, so that it lies over those scrolled beneath it.
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(ImVec2(flow.x - 6.0f, pin_y), ImVec2(flow.x + width + 6.0f, pin_y + pinned_h),
                        u32(th.background));
    const int in_focus = hovered >= 0 ? hovered : focused;
    const bool on_picture = controls::keyboard_map(
        th, small, binds, in_focus, listening ? m->capture_btn : -1, ImVec2(flow.x, pin_y), width,
        map_h);
    const char* caption =
        listening ? tr("Press a key. Esc cancels, Backspace leaves it without one.",
                       "Pulsa una tecla. Esc cancela, Retroceso la deja sin tecla.")
        : in_focus >= 0 && !on_picture
            ? tr("That assignment has no key on this picture.",
                 "Esa asignación no tiene una tecla en este dibujo.")
            : tr("Choose an assignment to change its key. The keyboard player uses them.",
                 "Elige una asignación para cambiar su tecla. Las usa quien tenga el teclado.");
    draw->AddText(small, small->FontSize, ImVec2(flow.x + 2.0f, pin_y + map_h + 6.0f),
                  u32(listening ? th.warn : th.text_muted), caption);
    const float titles_y = pin_y + map_h + kCaption + 3.0f;
    draw->AddText(strong, strong->FontSize, ImVec2(flow.x + 18.0f, titles_y), u32(th.text_muted),
                  tr("Keyboard key", "Tecla del teclado"));
    draw->AddText(strong, strong->FontSize, ImVec2(flow.x + second + 18.0f, titles_y),
                  u32(th.text_muted), tr("GBA control", "Control de GBA"));
    ImGui::SetCursorScreenPos(after);
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
}

void Launcher::Impl::controls_page(LauncherModel* m, const LauncherTheme& th) {
    heading(th, tr("Controls", "Controles"));
    const float width = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 10.0f));

    const char* const devices[4] = {tr("Keyboard", "Teclado"), "Xbox", "Switch Pro",
                                    "PlayStation"};
    static const char* const ids[4] = {"ctl.keyboard", "ctl.xbox", "ctl.switch", "ctl.playstation"};
    for (int i = 0; i < 4; ++i) {
        if (i) ImGui::SameLine();
        if (pill(th, ids[i], devices[i], static_cast<int>(map_device) == i, (width - 30.0f) / 4.0f)) {
            launcher_model_cancel_capture(m);
            map_device = static_cast<controls::Device>(i);
        }
    }

    ImFont* small = small_font ? small_font : ImGui::GetFont();
    ImFont* strong = strong_font ? strong_font : ImGui::GetFont();
    if (map_device == controls::Device::Keyboard) {
        keyboard_assignments(m, th, width);
    } else {
        controls::pad_map(th, small, strong, map_device);
        ImGui::PushTextWrapPos(0.0f);
        text(nullptr, th.text_muted,
             tr("Controller buttons are fixed in this version; only the keyboard can be changed.",
                "En esta versión los botones del mando son fijos; solo se puede cambiar el "
                "teclado."));
        if (map_device == controls::Device::Switch) {
            text(nullptr, th.text_muted,
                 tr("In the game A and B follow their letters. These menus confirm with B, the "
                    "bottom button.",
                    "En el juego A y B siguen sus letras. En estos menús se confirma con B, el "
                    "botón de abajo."));
        }
        ImGui::PopTextWrapPos();
    }
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0.0f, 8.0f));
    hotkeys(m, th, width);
    // The stock identity panel, for a build that offers it.
    const LauncherPanel* identity = launcher_panel_find("identity");
    if (identity && launcher_panel_available(identity, m)) identity->draw(m, &th);
}

// The launcher's keyboard shortcuts (config.ini [KeyMap]), set the way the stock
// panel sets them. Drawn in the page itself: arrows and the D-pad do not reach a
// panel's own window while it is below the edge.
void Launcher::Impl::hotkeys(LauncherModel* m, const LauncherTheme& th, float width) {
    const SystemProfile* profile = static_cast<const SystemProfile*>(m->profile);
    std::uint32_t mask = profile ? profile->hotkeys_mask : LNG_HOTKEYS_ALL;
    if (m->has_solar_sensor) mask |= LNG_HOTKEYS_SOLAR;
    if (m->has_open_launcher_hotkey) mask |= 1u << LNG_HK_OPEN_LAUNCHER;
    const auto name = [](LngHotkey h) {
        switch (h) {
            case LNG_HK_FULLSCREEN: return tr("Fullscreen", "Pantalla completa");
            case LNG_HK_PAUSE: return tr("Pause", "Pausa");
            case LNG_HK_TURBO: return tr("Fast-forward", "Avance rápido");
            case LNG_HK_WINDOW_BIGGER: return tr("Window bigger", "Agrandar ventana");
            case LNG_HK_WINDOW_SMALLER: return tr("Window smaller", "Reducir ventana");
            case LNG_HK_VOLUME_UP: return tr("Volume up", "Subir volumen");
            case LNG_HK_VOLUME_DOWN: return tr("Volume down", "Bajar volumen");
            case LNG_HK_DISPLAY_PERF: return tr("FPS readout", "Mostrar FPS");
            default: return launcher_hotkey_name(h);
        }
    };
    text(card_font, th.text, tr("Keyboard shortcuts", "Atajos del teclado"));
    if (m->hk_capturing) {
        text(nullptr, th.warn,
             tr("Press the keys. Esc cancels, Backspace leaves it without any.",
                "Pulsa las teclas. Esc cancela, Retroceso lo deja sin ninguna."));
    }
    const float cell = (width - 10.0f) / 2.0f;
    int shown = 0;
    for (int h = 0; h < LNG_HK_COUNT; ++h) {
        if (!(mask & (1u << h))) continue;
        if (shown++ % 2) ImGui::SameLine(0.0f, 10.0f);
        const bool this_one = m->hk_capturing && m->capture_hk == static_cast<LngHotkey>(h);
        char label[160], id[16];
        std::snprintf(label, sizeof(label), "%s:  %s###hotkey%d", name(static_cast<LngHotkey>(h)),
                      this_one ? tr("press the keys...", "pulsa las teclas...")
                      : m->hotkeys[h][0] ? m->hotkeys[h]
                                         : tr("(none)", "(ninguna)"),
                      h);
        std::snprintf(id, sizeof(id), "ctl.hotkey%d", h);
        focus_before(id);
        if (this_one) ImGui::PushStyleColor(ImGuiCol_Button, vec(th.accent_dim));
        if (ImGui::Button(label, ImVec2(cell, 36.0f))) {
            launcher_model_begin_hk_capture(m, static_cast<LngHotkey>(h));
        }
        if (this_one) ImGui::PopStyleColor();
    }
}

void Launcher::Impl::settings(LauncherModel* m, const LauncherTheme& th) {
    heading(th, tr("Display settings", "Ajustes de imagen"));
    text(nullptr, th.text_muted,
         tr("Saved when you start a game; theme and language at once.",
            "Se guardan al empezar a jugar; tema e idioma, al momento."));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.0f, 10.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f, 10.0f));

    const char* const modes[] = {tr("Windowed", "En ventana"),
                                 tr("Borderless", "Completa sin bordes"),
                                 tr("Exclusive", "Completa exclusiva")};
    int mode = std::clamp(m->s.fullscreen, 0, 2);
    // Local play opens Exclusive as borderless (fs_local.cpp).
    if (choice(th, "set.mode", tr("Display mode", "Modo de pantalla"),
               mode == 2 ? tr("Local play uses Borderless instead",
                              "El juego local usa sin bordes en su lugar")
                         : nullptr,
               modes, 3, mode)) {
        launcher_model_set_fullscreen(m, mode);
    }

    static const char* const scales[] = {"1\xC3\x97", "2\xC3\x97", "3\xC3\x97",
                                         "4\xC3\x97", "5\xC3\x97", "6\xC3\x97"};
    int scale = std::clamp(m->s.window_scale, 1, 6) - 1;
    const bool scale_changed =
        choice(th, "set.scale", tr("Window scale", "Tamaño de ventana"),
               tr("Applies in windowed mode", "Se aplica en modo ventana"), scales, 6, scale);
    // A saved value above 6 stays until the player picks another.
    if (scale_changed) launcher_model_set_scale(m, scale + 1);

    const char* const screens[] = {tr("Direct colors (Raw)", "Colores directos (Raw)"),
                                   tr("Unlit", "Sin luz (Unlit)"),
                                   tr("Frontlit", "Luz frontal (Frontlit)"),
                                   tr("Backlit", "Retroiluminada (Backlit)"),
                                   tr("Classic", "Clásico (Classic)")};
    int screen = std::clamp(m->s.screen_kind, 0, 4);
    if (choice(th, "set.screen", tr("Screen model", "Modelo de pantalla"), nullptr, screens, 5,
               screen)) {
        m->s.screen_kind = screen;
    }

    const char* const off_on[] = {tr("Off", "No"), tr("On", "Sí")};
    int linear = m->s.linear_filter ? 1 : 0;
    if (choice(th, "set.linear", tr("Linear filtering", "Filtrado lineal"),
               kSinglePlayerOffered || kOnlineOffered
                   ? tr("Single-player and online", "Un jugador y en línea")
                   : tr("Single player and online only (coming soon)",
                        "Solo un jugador y en línea (muy pronto)"),
               off_on, 2, linear)) {
        launcher_model_toggle_filter(m);
    }

    ImGui::AlignTextToFramePadding();
    text(nullptr, th.text_muted,
         tr("Local image size and aspect ratio", "Tamaño y proporción del juego local"));
    ImGui::SameLine(0.0f, 28.0f);
    focus_before("set.local");
    ImGui::BeginDisabled(setup.fixed_slot >= 0);
    const bool open_local = ImGui::Button(
        tr("Open Local play  >", "Abrir Multijugador local  >"));
    ImGui::EndDisabled();

    ImGui::Dummy(ImVec2(0.0f, 12.0f));
    text(card_font, th.text, tr("Sound", "Sonido"));
    {
        const ImVec2 at = row_begin(th, tr("Volume", "Volumen"), nullptr);
        focus_before("set.volume");
        ImGui::SliderInt("##volume", &m->s.volume, 0, 100, "%d%%");
        row_end(at);
    }

    ImGui::Dummy(ImVec2(0.0f, 12.0f));
    text(card_font, th.text, "Launcher");
    const char* const themes[] = {tr("Dark", "Oscuro"), tr("Light", "Claro")};
    int theme = prefs.theme == ui::Theme::Light ? 1 : 0;
    if (choice(th, "set.theme", tr("Theme", "Tema"), nullptr, themes, 2, theme)) {
        prefs.theme = theme ? ui::Theme::Light : ui::Theme::Dark;
        restyle = true;
        save_prefs();
    }
    // Each language under its own name.
    static const char* const languages[] = {"English", "Espa\xC3\xB1ol"};
    int language = prefs.language == ui::Language::Spanish ? 1 : 0;
    // What the Spanish pages still show in English (checked 28 Nov 2026; Game
    // files redone 30 Nov 2026).
    std::string english = tr(
        "Still in English in Spanish: More keyboard options, some key names, the original save "
        "panel and dialogs of the launcher, and save errors.",
        "A\xC3\xBAn en ingl\xC3\xA9s: M\xC3\xA1s opciones del teclado, algunos nombres de "
        "teclas, el panel de partida y los di\xC3\xA1logos del launcher original, y los errores "
        "del guardado.");
    if (kModsOffered || kOnlineOffered) {
        english += tr(" Netplay and Mods too.", " Tambi\xC3\xA9n Netplay y Mods.");
    }
    if (choice(th, "set.language", tr("Language", "Idioma"), english.c_str(), languages, 2,
               language)) {
        prefs.language = language ? ui::Language::Spanish : ui::Language::English;
        ui::set_language(prefs.language);
        notice.clear();
        save_prefs();
    }
    // The last row the arrows reach, with a long note and a row after it that
    // may be closed to them: show the end of the page, once.
    if (choice_focused && !language_in_view) ImGui::SetScrollY(ImGui::GetScrollMaxY());
    language_in_view = choice_focused;
    int skip = m->s.skip_launcher ? 1 : 0;
    // Skipping leads to single player, so the alpha keeps the saved choice and
    // shows the launcher anyway (main.cpp).
    if (choice(th, "set.skip", tr("Skip the launcher on start", "Saltar el launcher al iniciar"),
               kSinglePlayerOffered ? nullptr
                                    : tr("Not used in this alpha; your choice is kept",
                                         "Sin efecto en esta alfa; tu elección se conserva"),
               off_on, 2, skip, kSinglePlayerOffered)) {
        if (skip) {
            confirm = Confirm::SkipLauncher;
            confirm_opening = true;
        } else {
            m->s.skip_launcher = 0;
        }
    }
    if (launcher_model_can_restore_defaults(m)) {
        focus_before("set.restore");
        if (ImGui::Button(tr("Restore defaults", "Restablecer valores"))) {
            confirm = Confirm::RestoreDefaults;
            confirm_opening = true;
        }
    }
    ImGui::PopStyleVar(2);

    if (open_local) {
        if (!playable(m)) {
            need_game_files(m);
        } else {
            show_local(m, "local.players");
        }
    }
}

void Launcher::Impl::confirm_dialog(LauncherModel* m, const LauncherTheme& th) {
    if (confirm == Confirm::None) return;
    const bool skip = confirm == Confirm::SkipLauncher;
    if (confirm_opening) {
        ImGui::OpenPopup("###confirm");
        confirm_opening = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    const char* title =
        skip ? tr("Skip the launcher?###confirm", "¿Saltar el launcher?###confirm")
             : tr("Restore default settings?###confirm", "¿Restablecer los ajustes?###confirm");
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f, 20.0f));
    const bool open = ImGui::BeginPopupModal(
        title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar();
    if (!open) {
        confirm = Confirm::None;
        return;
    }
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 440.0f);
    text(nullptr, th.text,
         skip ? tr("The game will open at the file screen. Go back from it to see the "
                   "launcher again.",
                   "El juego se abrirá en la pantalla de archivos. Vuelve atrás desde ella "
                   "para ver otra vez el launcher.")
              : tr("This resets display, sound, control and launcher settings. Your ROM, saves "
                   "and save states are not changed.",
                   "Se restablecen los ajustes de imagen, sonido, controles y launcher. La ROM, "
                   "las partidas y los estados guardados no cambian."));
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool cancel = ImGui::Button(tr("Cancel", "Cancelar"), ImVec2(150.0f, 38.0f)) ||
                        ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
                        ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
    ImGui::SameLine();
    const bool accept = ImGui::Button(skip ? tr("Skip it", "Saltarlo")
                                           : tr("Restore", "Restablecer"),
                                      ImVec2(150.0f, 38.0f));
    if (accept) {
        if (skip) launcher_model_skip_confirm(m);
        else launcher_model_restore_defaults(m);
    }
    if (accept || cancel) {
        confirm = Confirm::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// Mods is not offered: whatever asks for it gets this over the page it was asked
// from, and Dear ImGui returns the focus to where it was.
void Launcher::Impl::mods_notice(const LauncherTheme& th) {
    if (mods_asked) {
        ImGui::OpenPopup("###mods");
        mods_asked = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f, 20.0f));
    const bool open = ImGui::BeginPopupModal(
        tr("Mods in development###mods", "Mods en desarrollo###mods"), nullptr,
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove);
    ImGui::PopStyleVar();
    if (!open) return;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 420.0f);
    text(nullptr, th.text,
         tr("Sorry, we’re still working on mod support.",
            "Lo sentimos, todavía estamos trabajando en la sección de mods."));
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    const bool appearing = ImGui::IsWindowAppearing();
    if (appearing) {
        ImGui::SetKeyboardFocusHere();
        ImGui::SetNavCursorVisible(true);
    }
    bool close = ImGui::Button(tr("Got it", "Entendido"), ImVec2(150.0f, 38.0f));
    close |= !appearing && (ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
                            ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false));
    if (close) {
        ImGui::CloseCurrentPopup();
        ImGui::SetNavCursorVisible(true);   // show where the focus went back to
    }
    ImGui::EndPopup();
}

void Launcher::Impl::closing() {
    if (panel) {
        if (result.pick != Pick::Local) result.local = panel->local();
        panel.reset();   // while SDL is still up: it may hold controllers
    }
}

bool opengl_failed() { return launcher_backend_gl_failed() != 0; }

}  // namespace fsr::sala
