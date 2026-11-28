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
```

Number 0004 is not in this repository (a local patch, not published).

CMake stops with a message if a required patch is missing. Do not commit
inside `gbarecomp`; `git status` showing `m gbarecomp` is expected (the BIOS
step also changes a file there).

| Patch | Why | Upstream |
|---|---|---|
| `gbarecomp/0001-runtime-request-quit.patch` | `gbarecomp::request_quit()` ends `run_game()` cleanly from a hook, so quitting Four Swords returns to the launcher with the save flushed (docs/DESIGN.md §8.1) | PR pending |
| `gbarecomp/0002-link-hub-transfer-time-override.patch` | `GbaLinkHub::set_multiplayer_transfer_cycles()` lets a game shorten a cable transfer; Four Swords uses 5,243 cycles for 2-4 GBAs, or its lobby handshake never finishes (docs/DESIGN.md §9-10) | PR pending |
| `gbarecomp/0003-host-window-gamepad-switch.patch` | `HostWindow::set_gamepad_enabled()` turns off the window's built-in controller, so local multiplayer can give each player their own controller and no device drives two players (docs/DESIGN.md §10) | PR pending |
| `gbarecomp/0005-ppu-wide-candidate-init.patch` | The expanded compositor initializes only the columns it uses instead of two 1280-entry arrays on every scanline; same pixels, less CPU in any expanded view. Written and measured with the unpublished patch 0004 also applied; the stack without it was built and checked on 27 Nov 2026, not timed | Not sent. 26 Nov 2026: identical output on 20,000 random states and in game; about 0.9–1.1 ms less per frame with four 16:9 views (docs/DESIGN.md §10) |

When a patch is merged upstream, update the submodule past it and delete the
patch file, its row here and the CMake check.
