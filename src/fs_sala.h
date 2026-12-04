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
