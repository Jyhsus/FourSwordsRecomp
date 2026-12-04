#pragma once
// fs_sala.h — the launcher's "Sala" pages (docs/DESIGN.md section 12): the
// header, Home, Settings and the file screen, drawn in the recomp-ui
// launcher's own window through its host hooks (patches/recomp-ui). Controls,
// Mods and Netplay keep the launcher's stock pages. Built only with
// GBAGAME_RECOMP_UI.

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

#include "fs_local.h"
#include "fs_ui_prefs.h"
#include "launcher_theme.h"

namespace fsr::sala {

// The Sala colours and radii of a theme, over `colours`.
void theme_colours(ui::Theme theme, LauncherTheme& colours);

struct Setup {
    std::filesystem::path ui_file;   // theme and language (fs_ui_prefs.h)
    LocalPlan local;                 // the last Local choices
    int fixed_slot = -1;             // --slot: Play starts that file at once
    std::string rom_sha1;            // of the ROM the Game files page asks for
    // The .sav run_game() will use with this ROM.
    std::function<std::filesystem::path(const std::string& rom)> save_path;
    // Option B (the launcher-only program): the folder where the game is prepared and
    // this program's build; empty folder = the game is here and nothing is prepared.
    std::filesystem::path prepare_root;
    std::string build;
    // --open-local: go on to Local play at once with the remembered ROM.
    bool open_local = false;
    // The prepared game did not start: offer the preparation again.
    bool ignore_marker = false;
    // Another Pedestal window is preparing in this folder (its lock is taken).
    bool busy = false;
    // Why the game prepared earlier cannot be used (English, from prepare::is_ready); "" if none.
    std::string prepare_note;
};

enum class Pick {
    None,    // nothing chosen on these pages (skipped, netplay, another route)
    Slot,    // play the file `slot`
    Local,   // local multiplayer with `local`
};

struct Result {
    Pick pick = Pick::None;
    int slot = -1;
    LocalPlan local;
    bool shown = false;   // the launcher's window ran with these pages
    bool handoff = false; // the game was prepared: start it (option B)
};

// Registers the pages with the launcher for as long as the object lives.
class Launcher {
public:
    explicit Launcher(Setup setup);
    ~Launcher();
    Launcher(const Launcher&) = delete;
    Launcher& operator=(const Launcher&) = delete;

    // What the player chose in the launcher run.
    const Result& result() const;

    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
};

// True when the last launcher run ended because its window had no OpenGL 3.3
// (the notice was already shown): the program should exit with an error code.
bool opengl_failed();

}  // namespace fsr::sala
