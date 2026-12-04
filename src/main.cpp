// main.cpp — FourSwordsRecomp entry point.
//
//   FourSwordsRecomp [--bios <path>] [--rom <path>] [--slot 1-3]
//                    [--local 1,guest,...] [--local-scale fit|integer]
//                    [--local-keyboard 1-4|none] [--local-view 3:2|16:9]
//                    [game.toml]
//
// The player supplies their own USA cartridge dump ("A Link to the Past &
// Four Swords", game code AZLE), hash-checked before any game code runs. The
// GBA BIOS is a replacement built into the program (section 8.2, fs_bios.h);
// only the -DFSR_FREE_BIOS=OFF reference build asks for a retail dump. Windowed play opens the recomp-ui launcher with
// the Sala pages (src/fs_sala.cpp, docs/DESIGN.md section 12): Home, Settings
// and the file screen (src/fs_slots_ui.cpp) in one window; quitting Four Swords
// comes back to it (section 8.1). Local play starts local split-screen play
// (src/fs_local.cpp, section 10); what is chosen on its Local page is kept
// between runs (src/fs_prefs.h).

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "fsr_revision.h"
#include "fs_sysinfo.h"
#include "runtime.h"
#include "fs_bios.h"
#include "fs_boot.h"
#include "fs_save.h"
#if defined(GBAGAME_NETPLAY)
#include "multiplayer_launch.h"
#include "gba_netplay_build_identity.h"
#endif
#if defined(GBAGAME_RECOMP_UI)
#include "game_launcher_boot.h"
#include "asset_picker.h"
#include "fs_modes.h"
#include "fs_prefs.h"
#include "fs_prepare.h"
#include "fs_gl_notice.h"
#include "fs_sala.h"
#include "fs_slots_ui.h"
#include "fs_ui_prefs.h"
#include "fs_volume.h"
#endif

namespace {
constexpr const char* kRomSha1   = "a272055abbbf6c26b0cd54c87395d01699589161";
constexpr const char* kRomSha256 =
    "f328f8f07d736288a00c80d31cc1630f3aa02aaf20efdcba73d31dae832b5d76";
constexpr std::uint32_t kRomCrc32 = 0x8E91CD13u;
constexpr const char* kDefaultSave = "saves/four_swords_usa.sav";

// Removes "--slot N" from args. Returns the 0-based slot, -1 when absent and
// -2 on a bad value.
int take_slot_argument(std::vector<std::string>& args) {
    for (std::size_t i = 1; i < args.size(); ++i) {
        if (args[i] != "--slot") continue;
        if (i + 1 >= args.size()) return -2;
        const std::string value = args[i + 1];
        args.erase(args.begin() + static_cast<std::ptrdiff_t>(i),
                   args.begin() + static_cast<std::ptrdiff_t>(i) + 2);
        if (value.size() != 1 || value[0] < '1' || value[0] > '3') return -2;
        return value[0] - '1';
    }
    return -1;
}

// Last value of a "--flag value" pair, or "".
std::string flag_value(const std::vector<std::string>& args, const char* flag) {
    std::string value;
    for (std::size_t i = 1; i + 1 < args.size(); ++i) {
        if (args[i] == flag) value = args[i + 1];
    }
    return value;
}

// The folder of the running program. A shortcut or a console may start it from
// another working folder, so the module's own path is asked for.
std::filesystem::path program_folder(const std::string& argv0) {
#if defined(_WIN32)
    wchar_t buffer[32768];
    const DWORD length = GetModuleFileNameW(nullptr, buffer, 32768);
    if (length > 0 && length < 32768) return std::filesystem::path(buffer).parent_path();
#endif
    std::error_code ec;
    return std::filesystem::absolute(argv0, ec).parent_path();
}

// The .sav run_game() will use: --save-path, else game.toml's [save] path
// (kDefaultSave, relative to the .toml: the development layout), else the
// saves folder inside the program's own folder (the portable layout). A .sav
// beside the ROM is neither read nor written.
std::filesystem::path save_path_argument(const std::vector<std::string>& args) {
    if (std::string path = flag_value(args, "--save-path"); !path.empty()) return path;
    std::filesystem::path toml = "game.toml";
    for (std::size_t i = 1; i < args.size(); ++i) {
        if (args[i].size() > 5 && args[i].compare(args[i].size() - 5, 5, ".toml") == 0 &&
            args[i - 1] != "--save-path") {
            toml = args[i];
        }
    }
    std::error_code ec;
    if (std::filesystem::exists(toml, ec)) {
        return (std::filesystem::absolute(toml, ec).parent_path() / kDefaultSave)
            .lexically_normal();
    }
    return fsr::save::portable_save_path(program_folder(args.empty() ? "" : args[0]));
}

#if defined(GBAGAME_RECOMP_UI)
// Removes "--local LIST" from args (section 10): 2-4 comma-separated players,
// each a file 1-4 or "guest". plan.players stays 0 when absent; false on a
// bad value.
bool take_local_argument(std::vector<std::string>& args, fsr::LocalPlan& plan) {
    plan.players = 0;
    for (std::size_t i = 1; i < args.size(); ++i) {
        if (args[i] != "--local") continue;
        if (i + 1 >= args.size()) return false;
        const std::string value = args[i + 1];
        args.erase(args.begin() + static_cast<std::ptrdiff_t>(i),
                   args.begin() + static_cast<std::ptrdiff_t>(i) + 2);
        std::size_t start = 0;
        int players = 0;
        while (start <= value.size()) {
            const std::size_t comma = std::min(value.find(',', start), value.size());
            const std::string item = value.substr(start, comma - start);
            if (players == fsr::kLocalMaxPlayers) return false;
            if (item == "guest") {
                plan.file[players++] = fsr::kGuestFile;
            } else if (item.size() == 1 && item[0] >= '1' &&
                       item[0] < '1' + fsr::save::kFileCount) {
                plan.file[players++] = item[0] - '1';
            } else {
                return false;
            }
            start = comma + 1;
        }
        plan.players = players;
        return players >= 2;
    }
    return true;
}

// Removes "--flag value" from args and returns the value, or "" when absent.
std::string take_value_argument(std::vector<std::string>& args, const char* flag) {
    for (std::size_t i = 1; i + 1 < args.size(); ++i) {
        if (args[i] != flag) continue;
        const std::string value = args[i + 1];
        args.erase(args.begin() + static_cast<std::ptrdiff_t>(i),
                   args.begin() + static_cast<std::ptrdiff_t>(i) + 2);
        return value;
    }
    return "";
}

// Removes a bare "--flag" from args; true when it was there.
bool take_flag(std::vector<std::string>& args, const char* flag) {
    for (std::size_t i = 1; i < args.size(); ++i) {
        if (args[i] == flag) {
            args.erase(args.begin() + static_cast<std::ptrdiff_t>(i));
            return true;
        }
    }
    return false;
}

// This program's own build, as the preparation marker names it.
std::string build_id() {
    return std::string("v") + FSR_VERSION + " " + FSR_GIT_COMMIT + (FSR_GIT_DIRTY ? "+" : "");
}

// Same cases in which the launcher seam stays out of the way (headless and
// scripted runs); the file screen is part of the launcher, so it does too.
bool interactive(const std::vector<std::string>& args) {
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& s = args[i];
        if (s == "--tcp" || s == "--steps" || s == "--frames" || s == "--no-window" ||
            s == "--dump-bmp" || s == "--dump-png" || s == "--load-state" ||
            s == "--replay-diagnostic" || s == "--rom" || s == "--help" || s == "-h" ||
            s == "--no-launcher") {
            return false;
        }
    }
    const char* env = std::getenv("GBARECOMP_NO_LAUNCHER");
    return !(env && env[0] && env[0] != '0');
}

// The player's ROM for the file screen's own window, where no launcher has named
// it: the one in rom.cfg, else a file dialog, as run_game() resolves it. "" when
// none is chosen; any other dump is refused, since a new .sav is built from it.
std::string find_rom(const char* argv0) {
    gbarecomp::AssetSpec spec;
    spec.display_name = "game ROM";
    spec.dialog_filter = "GBA ROM (*.gba;*.GBA)\0*.gba;*.GBA\0All Files (*.*)\0*.*\0";
    spec.dialog_title = "Select the game ROM (.gba)";
    spec.cache_filename = "rom.cfg";
    spec.expected_sha1 = kRomSha1;
    spec.expected_crc32 = kRomCrc32;
    spec.hash_mismatch_is_error = true;
    const gbarecomp::AssetResult found = gbarecomp::resolve_asset("", spec, argv0);
    return found.ok ? found.path : std::string();
}
#endif
}  // namespace

int main(int argc, char** argv) {
    // Read the recompiled code from disk now, in the background, rather than
    // piece by piece the first time each part runs during play: on a hard
    // disk those reads stalled frames for up to 0.7 s (24 Nov 2026).
    fsr::prefetch_own_image();
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--version") == 0) {
            std::printf("FourSwordsRecomp v%s\ncommit %s%s\nengine %s, patches %s\n", FSR_VERSION,
                        FSR_GIT_COMMIT, FSR_GIT_DIRTY ? " (with local changes)" : "",
                        FSR_ENGINE_COMMIT, FSR_ENGINE_PATCHES);
            std::printf(fsr::builtin_bios().empty()
                            ? "REFERENCE BUILD: uses your own retail GBA BIOS, do not distribute\n"
                            : "BIOS: replacement built in (Cult-of-GBA, MIT, (c) DenSinH and fleroviux)\n");
            return 0;
        }
        if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            std::printf("FourSwordsRecomp [--bios <path>] [--rom <path>] [--slot 1-3]\n"
                        "                 [--local 1,guest,...] [game.toml]\n"
                        "Needs your own USA AZLE cartridge dump%s.\n"
                        "--slot starts that cartridge file directly in Four Swords.\n"
                        "--local starts 2-4 linked GBAs in split screen, one file\n"
                        "(1-4, each at most once) or guest per player; file 4 is kept in\n"
                        "<save>.file4.sav. Player N uses\n"
                        "controller N (by its player light); --local-keyboard gives the\n"
                        "keyboard to a player too (default 1). --local-scale integer\n"
                        "keeps whole-number pixels; fit (default) fills the window.\n"
                        "--local-view 16:9 shows more of the stage to each side\n"
                        "(experimental); 3:2 is the original picture.\n"
                        "The file screen's Multiplayer > Local page keeps its choices in\n"
                        "fsr_local_settings.ini next to the program; the --local-* flags\n"
                        "override them. --local itself never reads or writes that file.\n",
                        fsr::builtin_bios().empty() ? " and your own GBA BIOS" : "");
            return 0;
        }
    }

    gbarecomp::RunOptions opts;
    std::vector<std::string> args(argv, argv + argc);

#if defined(GBAGAME_RECOMP_UI)
    // Option B (docs/DESIGN.md section 12): "Pedestal.exe" holds the launcher only. A
    // game already prepared for this build starts at once; otherwise the launcher's
    // Prepare page makes it from the player's ROM.
    const bool open_local = take_flag(args, "--open-local");
    const std::filesystem::path root = program_folder(argv[0]);
    bool marker_failed = false;
    bool other_running = false;
    std::string marker_note;
    if (fsr::prepare::launcher_only()) {
        std::string why;
        // Online play is not offered in this alpha ("Coming Soon", fs_modes.h), and this program has no
        // game to run it with: refuse the netplay flags as well, so no way in is left.
        for (const std::string& a : args) {
            if (a.rfind("--netplay-", 0) == 0) {
                std::fprintf(stderr, "Online play is coming soon; this program only prepares the game.\n");
                return 2;
            }
        }
        const std::string build = build_id();
        if (interactive(args) && fsr::prepare::is_ready(root, kRomSha1, build, &why)) {
            std::vector<std::string> rest(args.begin() + 1, args.end());
            std::string error;
            if (fsr::prepare::start_prepared(root, rest, &error)) return 0;
            std::fprintf(stderr, "[fsr] the prepared game did not start: %s\n", error.c_str());
            marker_failed = true;
        } else if (!interactive(args)) {
            std::fprintf(stderr, "This program only prepares the game; open it without options.\n");
            return 2;
        } else {
            std::error_code exists_error;
            other_running = fsr::prepare::busy(root);
            // A record or a program that is there but cannot be used: the page says why.
            if (!other_running && (std::filesystem::exists(root / fsr::prepare::kMarkerName, exists_error) ||
                                   std::filesystem::exists(root / fsr::prepare::kProgramName, exists_error))) {
                marker_note = why;
            }
            std::fprintf(stderr, "[fsr] game not prepared yet (%s)%s\n", why.c_str(),
                         other_running ? "; another preparation is running here" : "");
        }
    }
#endif

    // Section 8.1: start a cartridge file slot without "CHOOSE A FILE".
    const int slot = take_slot_argument(args);
    if (slot == -2) {
        std::fprintf(stderr, "--slot needs 1, 2 or 3\n");
        return 1;
    }
    if (slot >= 0) {
        std::string error;
        const auto image = fsr::save::Image::load(save_path_argument(args), &error);
        if (!image) {
            std::fprintf(stderr, "--slot: %s\n", error.c_str());
            return 1;
        }
        if (!image->slots()[slot].used) {
            std::fprintf(stderr, "--slot: file %d is empty\n", slot + 1);
            return 1;
        }
        // The game reads the file on disk: it must not find what it would drop.
        if (!fsr::save::recover_on_disk(save_path_argument(args), &error)) {
            std::fprintf(stderr, "--slot: %s\n", error.c_str());
            return 1;
        }
        fsr::set_boot_slot(slot);
    }

#if defined(GBAGAME_RECOMP_UI)
    // Section 10: local split-screen multiplayer without the launcher.
    fsr::LocalPlan local;
    if (!take_local_argument(args, local)) {
        std::fprintf(stderr, "--local needs 2 to 4 players: 1 to 4 or guest, comma-separated\n");
        return 1;
    }
    const std::string local_scale = take_value_argument(args, "--local-scale");
    const std::string local_keyboard = take_value_argument(args, "--local-keyboard");
    if ((!local_scale.empty() && local_scale != "fit" && local_scale != "integer") ||
        (!local_keyboard.empty() && local_keyboard != "none" &&
         (local_keyboard.size() != 1 || local_keyboard[0] < '1' || local_keyboard[0] > '4'))) {
        std::fprintf(stderr, "--local-scale needs fit or integer; --local-keyboard a player or none\n");
        return 1;
    }
    const std::string local_view = take_value_argument(args, "--local-view");
    if (!local_view.empty() && local_view != "3:2" && local_view != "16:9") {
        std::fprintf(stderr, "--local-view needs 3:2 or 16:9\n");
        return 1;
    }
    const fsr::prefs::LocalFlags local_flags{local_scale, local_keyboard, local_view};
    fsr::prefs::apply_flags(local_flags, local);
    if (local.players) {
        local.save_path = save_path_argument(args);
        if (slot >= 0 || !fsr::valid_local_plan(local, fsr::save::files(local.save_path))) {
            std::fprintf(stderr, "--local: every file must be in use, and played once; no --slot\n");
            return 1;
        }
    }
#endif

#if defined(GBAGAME_NETPLAY)
    // Online play: every peer runs all 2-4 virtual GBAs locally and only
    // controller input crosses the network (see docs/DESIGN.md).
    opts.netplay = gbarecomp::make_gba_netplay_launch(
        "four-swords-usa", GBARECOMP_NETPLAY_BUILD_ID, kRomSha256,
        &fsr::setup_netplay_instance);
    opts.netplay->max_players = 4;
    try { gbarecomp::parse_gba_netplay_arguments(args, *opts.netplay); }
    catch (const std::exception& e) { std::fprintf(stderr, "netplay: %s\n", e.what()); return 1; }
#endif

    // Section 8.2: with the replacement BIOS built in, no BIOS file is asked
    // for, read or remembered.
    if (const auto bios = fsr::builtin_bios(); !bios.empty()) {
        opts.builtin_bios      = bios.data();
        opts.builtin_bios_size = bios.size();
    }

    opts.builtin_game_name  = "The Legend of Zelda: Four Swords (USA)";
    opts.builtin_rom_sha1   = kRomSha1;
    opts.builtin_rom_crc32  = kRomCrc32;
    opts.mod_game_id        = "four-swords-us";
    opts.launcher_region    = "USA";
    opts.launcher_game_config = "game.toml";
    opts.launcher_save_path = kDefaultSave;

#if defined(GBAGAME_RECOMP_UI)
    if (fsr::prepare::launcher_only() && (local.players || !interactive(args))) {
        std::fprintf(stderr, "This program only prepares the game; open it without options.\n");
        return 2;
    }
    if (local.players) {
        // run_game() checks the assets, then hands them to the local runner.
        gbarecomp::RunOptions local_opts = opts;
        local_opts.netplay = fsr::make_local_launch(local);
        std::vector<char*> av;
        for (auto& a : args) av.push_back(a.data());
        return gbarecomp::run_game(static_cast<int>(av.size()), av.data(), local_opts);
    }

    // Launcher -> file screen -> game, and back to the launcher when the
    // player quits Four Swords. run_game() may run more than once per process.
    const bool from_launcher = slot < 0 && interactive(args);
    bool reopen_launcher = false;
    // The Local page's choices: the defaults, then the file kept next to the
    // executable (fs_prefs.h), then the command line's own flags. --local
    // above never gets here, and scripted runs leave the file alone.
    const std::filesystem::path prefs_file =
        program_folder(argv[0]) / fsr::prefs::kFileName;
    fsr::LocalPlan last_local;
    if (from_launcher) fsr::prefs::load(prefs_file, last_local);
    // The game volume (config.ini, shared with the pause menu): a new installation
    // starts at 50%, not at full volume; a stored one, 0% included, is left alone.
    if (from_launcher) {
        std::string volume_error;
        if (!fsr::volume::seed_default(prefs_file.parent_path(), &volume_error) && !volume_error.empty()) {
            std::fprintf(stderr, "[fsr] default volume not written: %s\n", volume_error.c_str());
        }
    }
    fsr::prefs::apply_flags(local_flags, last_local);
    // The launcher's theme and language (fs_ui_prefs.h), next to the program.
    const std::filesystem::path ui_file =
        prefs_file.parent_path() / fsr::ui::kFileName;
    for (;;) {
        std::vector<std::string> run_args = args;
        // "Skip the launcher" would lead straight to single player: while that
        // mode is closed the launcher is shown anyway, and the saved choice kept.
        if (reopen_launcher || (from_launcher && !fsr::kSinglePlayerOffered)) {
            run_args.push_back("--launcher");
        }
        // Section 12: Home, Settings and the file screen are pages of the
        // launcher's window; `chosen` is what the player picked there.
        fsr::sala::Result chosen;
        {
            std::optional<fsr::sala::Launcher> pages;
            if (interactive(args)) {
                fsr::sala::Setup setup;
                setup.ui_file = ui_file;
                setup.local = last_local;
                setup.fixed_slot = slot;
                setup.rom_sha1 = kRomSha1;
                setup.open_local = open_local;
                setup.ignore_marker = marker_failed;
                setup.busy = other_running;
                setup.prepare_note = marker_note;
                if (fsr::prepare::launcher_only()) {
                    setup.prepare_root = root;
                    setup.build = build_id();
                }
                setup.save_path = [run_args](const std::string& rom) {
                    std::vector<std::string> with_rom = run_args;
                    if (!rom.empty()) with_rom.insert(with_rom.end(), {"--rom", rom});
                    return save_path_argument(with_rom);
                };
                pages.emplace(std::move(setup));
            }
            if (game_launcher_preboot(run_args, opts)) {
                // The player quit, or the launcher could not start OpenGL (it showed the notice).
                return fsr::sala::opengl_failed() ? fsr::kExitNoOpenGL : 0;
            }
            if (pages) chosen = pages->result();
        }
        if (fsr::prepare::launcher_only()) {
            // The launcher-only program has no game to run: after a preparation it
            // starts the one it made, on Local, with the ROM the launcher remembered.
            std::string error;
            if (chosen.handoff &&
                fsr::prepare::start_prepared(root, {"--open-local"}, &error)) {
                std::fprintf(stderr, "[fsr] prepared game started with --open-local\n");
                return 0;
            }
            std::fprintf(stderr, "[fsr] %s\n", chosen.handoff ? error.c_str()
                                                              : "no game to start in this program");
            return 2;
        }
        if (from_launcher && !(opts.netplay && opts.netplay->enabled)) {
            fsr::SlotScreen screen;
            screen.save_path = save_path_argument(run_args);
            screen.rom_path = flag_value(run_args, "--rom");
            screen.local = last_local;
            int picked = chosen.slot;
            if (chosen.pick == fsr::sala::Pick::Local) {
                screen.local = chosen.local;
                screen.local.save_path = screen.save_path;
                picked = fsr::kSlotScreenLocal;
            } else if (chosen.pick == fsr::sala::Pick::None) {
                if (chosen.shown && !fsr::kSinglePlayerOffered) {
                    reopen_launcher = true;   // nothing picked: back to Home
                    continue;
                }
                // The launcher was skipped (or started the game by another
                // route): the file screen in its own window, as before.
                // Only a first .sav needs the ROM here.
                std::error_code save_error;
                if (screen.rom_path.empty() &&
                    !std::filesystem::exists(screen.save_path, save_error)) {
                    screen.rom_path = find_rom(argv[0]);
                }
                picked = fsr::run_slot_screen(screen);
            }
            if (picked == fsr::kSlotScreenNoGl) return fsr::kExitNoOpenGL;   // the notice was shown
            if (picked == fsr::kSlotScreenQuit) return 0;
            reopen_launcher = true;
            // Online rooms are the launcher's netplay page.
            if (picked == fsr::kSlotScreenBack || picked == fsr::kSlotScreenOnline) continue;
            if (picked == fsr::kSlotScreenLocal) {
                // Section 10: run_game() checks the assets and window settings,
                // then hands them to the local runner instead of single player.
                last_local = screen.local;
                // Kept before the game starts, so a crash does not lose them.
                std::string prefs_error;
                if (!fsr::prefs::save(prefs_file, last_local, &prefs_error)) {
                    std::fprintf(stderr, "[fsr] local settings not saved: %s\n", prefs_error.c_str());
                }
                gbarecomp::RunOptions local_opts = opts;
                fsr::LocalPlan session = screen.local;
                session.from_launcher = true;
                local_opts.netplay = fsr::make_local_launch(session);
                std::vector<char*> av;
                for (auto& a : run_args) av.push_back(a.data());
                const int rc = gbarecomp::run_game(static_cast<int>(av.size()), av.data(), local_opts);
                if (!fsr::quit_to_menu()) return rc;   // window closed, as in single player
                fsr::set_boot_slot(-1);
                continue;
            }
            // One player: the game reads the file on disk (see --slot above).
            std::string recover_error;
            if (!fsr::save::recover_on_disk(screen.save_path, &recover_error)) {
                std::fprintf(stderr, "[fsr] %s\n", recover_error.c_str());
                continue;
            }
            fsr::set_boot_slot(picked);
        }
        std::vector<char*> av;
        av.reserve(run_args.size());
        for (auto& a : run_args) av.push_back(a.data());
        const int rc = gbarecomp::run_game(static_cast<int>(av.size()), av.data(), opts);
        if (!from_launcher || !fsr::quit_to_menu()) return rc;
        fsr::set_boot_slot(-1);
    }
#else
    std::vector<char*> av;
    av.reserve(args.size());
    for (auto& a : args) av.push_back(a.data());
    return gbarecomp::run_game(static_cast<int>(av.size()), av.data(), opts);
#endif
}
