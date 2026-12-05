#pragma once
// fs_slots_ui.h — the file screen (docs/DESIGN.md section 8.1).
//
// Lists the player's 4 files with their names (the cartridge's 3 and one more,
// fs_save.h) and lets the player create, rename and erase them, and play one of
// the cartridge's. Every edit goes through fs_save (the same writes as the
// game) and is stored at once. It also holds the plan of local play for 2-4
// players, each with a file or as a guest (section 10).
//
// The launcher draws the files inside its own window and its Local play page
// shows and changes the plan (SlotPanel, section 12).
// run_slot_screen() is the same screen in a small SDL2 + OpenGL + Dear ImGui
// window of its own, for the runs where the launcher was skipped. Built only
// with GBAGAME_RECOMP_UI.

#include <filesystem>
#include <memory>

#include "fs_local.h"
#include "fs_save.h"

namespace fsr {

struct SlotScreen {
    std::filesystem::path save_path;  // the .sav run_game() will use
    std::filesystem::path rom_path;   // the player's ROM, for a first save
    LocalPlan local;                  // in: last choices; out: set when kSlotScreenLocal is returned
};

constexpr int kSlotScreenStay = 3;     // nothing chosen yet
constexpr int kSlotScreenBack = -1;    // back to the launcher
constexpr int kSlotScreenQuit = -2;    // window closed
constexpr int kSlotScreenLocal = -3;   // start local multiplayer (screen.local)
constexpr int kSlotScreenOnline = -4;  // the launcher, for its online rooms
constexpr int kSlotScreenNoGl = -5;    // no OpenGL 3.3: the notice was shown, the program should exit

// Returns the slot to play (0-2) or one of the kSlotScreen codes.
int run_slot_screen(SlotScreen& screen);

class SlotScreenImpl;

// The file screen drawn inside someone else's Dear ImGui window. Destroy it
// while SDL is still up: it may hold controllers open.
class SlotPanel {
public:
    explicit SlotPanel(const SlotScreen& screen);
    ~SlotPanel();
    SlotPanel(const SlotPanel&) = delete;
    SlotPanel& operator=(const SlotPanel&) = delete;

    const std::filesystem::path& save_path() const;
    // Reads the .sav again and puts the focus on the first file; for coming
    // back to the files.
    void reload();
    // The files and their dialogs, in the current window; without
    // can_play they are only created, renamed and erased. Returns the slot to
    // play (0-2) or kSlotScreenStay.
    int draw_files(bool can_play);
    // Prepares local play's plan: reads the .sav and gives player N the N-th
    // file in use. Controllers, keyboard and picture stay as chosen.
    void open_local();
    // The same plan as it was left, after reading the .sav again: a player whose
    // file is gone becomes a guest, and so does only the player of a file erased.
    void reopen_local();
    LocalPlan& local();
    const std::array<save::Slot, save::kFileCount>& slots() const;
    bool broken() const;   // a .sav that cannot be read: local play cannot start
    // The folder of the files and why nothing can be written there (from
    // save::can_write_beside), or "": local play cannot start either.
    const std::string& folder_problem() const;
    // True while that SDL_GameControllerButton of the controller is held.
    bool pad_held(const LocalPad& pad, int button);

private:
    std::unique_ptr<SlotScreenImpl> impl_;
};

}  // namespace fsr
