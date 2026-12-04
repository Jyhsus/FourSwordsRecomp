# Local patches to submodules

*Versión en español: [README.es.md](README.es.md)*

Engine changes belong upstream in [GBARecomp](https://github.com/mstan/gbarecomp).
Until a change is merged there, it lives here as a patch, written as an
upstream pull request (subject, description, diff), and is applied to the
submodule's working tree. The submodule pointer itself stays on an upstream
commit, so clones keep working.

Apply after cloning or updating the submodule:

```sh
git -C gbarecomp apply ../patches/gbarecomp/0001-runtime-request-quit.patch
git -C gbarecomp apply ../patches/gbarecomp/0002-link-hub-transfer-time-override.patch
git -C gbarecomp apply ../patches/gbarecomp/0003-host-window-gamepad-switch.patch
git -C gbarecomp apply ../patches/gbarecomp/0005-ppu-wide-candidate-init.patch
git -C gbarecomp apply ../patches/gbarecomp/0006-ppu-wide-bg-tile-rows.patch
git -C gbarecomp apply ../patches/gbarecomp/0007-host-window-host-ui.patch
git -C gbarecomp apply ../patches/gbarecomp/0008-runtime-builtin-bios.patch
git -C recomp-ui apply ../patches/recomp-ui/0001-launcher-host-ui.patch
git -C recomp-ui apply ../patches/recomp-ui/0002-launcher-gl-init-check.patch
```

The launcher patch is the same kind of file for
[recomp-ui](https://github.com/mstan/recomp-ui): do not commit inside
`recomp-ui` either, and expect `m recomp-ui` in `git status`.

Number 0004 is not in this repository (a local patch, not published).

0006 depends on 0005: apply it after 0005. It was written and measured on top
of it, and CMake checks it after the 0005 check, so a tree without 0005 stops
there. As text it also applies without 0005, which has not been built or
tested. It was measured with the unpublished patch 0004 also applied; the file
here keeps one line of context so that it applies without it. The stack in this
repository (0001–0003, 0005, 0006) was built and checked on 27 Nov 2026, not
timed (docs/DESIGN.md §10).

0007 is written on top of 0003: apply it after 0003, and remove it before
removing 0003. 0008 is written on top of 0001–0007: apply it last. With the
unpublished 0004 also applied, the seven patches applied in order to a clean
copy of the pinned engine sources on 28 Nov 2026 and matched the tree in use,
and the eight did the same on 30 Nov 2026. The stack as published here, without 0004
(0001–0003, 0005–0008 and recomp-ui 0001), was applied to a clean clone at the
pinned revisions on 2 Dec 2026; the program's own sources and the fs_* tests
built, and the 8 fs_* tests passed. The full executable was not linked in that
copy.

CMake stops with a message if a required patch is missing. Do not commit
inside `gbarecomp`; `git status` showing `m gbarecomp` is expected (the BIOS
step also changes a file there).

| Patch | Why | Upstream |
|---|---|---|
| `gbarecomp/0001-runtime-request-quit.patch` | `gbarecomp::request_quit()` ends `run_game()` cleanly from a hook, so quitting Four Swords returns to the launcher with the save flushed (docs/DESIGN.md §8.1) | PR pending |
| `gbarecomp/0002-link-hub-transfer-time-override.patch` | `GbaLinkHub::set_multiplayer_transfer_cycles()` lets a game shorten a cable transfer; Four Swords uses 5,243 cycles for 2-4 GBAs, or its lobby handshake never finishes (docs/DESIGN.md §9-10) | PR pending |
| `gbarecomp/0003-host-window-gamepad-switch.patch` | `HostWindow::set_gamepad_enabled()` turns off the window's built-in controller, so local multiplayer can give each player their own controller and no device drives two players (docs/DESIGN.md §10) | PR pending |
| `gbarecomp/0005-ppu-wide-candidate-init.patch` | The expanded compositor initializes only the columns it uses instead of two 1280-entry arrays on every scanline; same pixels, less CPU in any expanded view. Written and measured with the unpublished patch 0004 also applied; the stack without it was built and checked on 27 Nov 2026, not timed | Not sent. 26 Nov 2026: identical output on 20,000 random states and in game; about 0.9–1.1 ms less per frame with four 16:9 views (docs/DESIGN.md §10) |
| `gbarecomp/0006-ppu-wide-bg-tile-rows.patch` | In the native 240 columns of a background that no coordinate provider covers, the expanded compositor reads each map entry and tile row once and skips transparent rows, instead of repeating the lookup for every pixel; same pixels, same provider calls, less CPU in any expanded view | Not sent. Accepted by the maintainer on 27 Nov 2026 within the tested conditions. 27 Nov 2026: identical output on 6,052 built scenes, 20,000 random states and replays; about 1.7–2.0 ms less per frame in stage play and menu with four 16:9 views; p99 not measured; times from a tree with the unpublished 0004 applied (docs/DESIGN.md §10) |
| `gbarecomp/0007-host-window-host-ui.patch` | `HostWindow::set_host_ui()` lets a game see the window's events first and draw over the picture, and `set_screen_model()` changes the screen colours of an open window; used by local play's pause menu, which also keeps Escape from ending the session (docs/DESIGN.md §12). Without a registered host UI nothing changes | Not sent (28 Nov 2026) |
| `gbarecomp/0008-runtime-builtin-bios.patch` | `RunOptions::builtin_bios` lets a game build a freely licensed replacement BIOS into the program: no BIOS file is asked for, read or remembered, the launcher shows no BIOS row and local play accepts the image (docs/DESIGN.md §8.2). Without it nothing changes; the online runner is unchanged | Not sent (30 Nov 2026) |
| `recomp-ui/0001-launcher-host-ui.patch` | `launcher_backend_set_host_ui()` lets a game draw the launcher's header, pages and footer, set its theme and fonts, and start the game with the PLAY button's own checks; `launcher_backend_browse_rom()` (30 Nov 2026) runs the stock ROM picker from a host's button; used by the Sala pages (docs/DESIGN.md §12). Also two test hooks: scripted keys reach the SDL2 backend, and a virtual controller, which may carry a maker's USB ids. A host that does not register keeps the stock launcher | Not sent (27 Nov 2026) |
| `recomp-ui/0002-launcher-gl-init-check.patch` | The launcher ignored the value returned by `ImGui_ImplOpenGL3_Init()`: on a window without OpenGL 3 (no driver, a virtual machine) the next texture load crashed with `0xC0000005`. Now the failure is logged with the renderer and version, the host is told through the new `LauncherHostUi.gl_failed` callback (a plain English message box without one), the launcher closes before any texture is loaded and `launcher_backend_gl_failed()` tells the host to exit with an error code. Applies after 0001 (3 Dec 2026; checked in Windows Sandbox, docs/DESIGN.md §12 and PROGRESS) | Not sent (3 Dec 2026) |

When a patch is merged upstream, update the submodule past it and delete the
patch file, its row here and the CMake check.
