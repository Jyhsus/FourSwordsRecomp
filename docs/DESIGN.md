# FourSwordsRecomp — Design and Roadmap

*Versión en español: [DESIGN.es.md](DESIGN.es.md)*

This document explains **how** each goal of the project is meant to work, what
is already provided by [GBARecomp](https://github.com/mstan/gbarecomp), and
what still has to be built. Status markers: ✅ done · 🔧 in progress · 📋 planned · 🔬 research (may turn out impossible).

---

## 0. Ground rules

* **No Nintendo data in this repository.** No ROM, no BIOS, no generated code
  (it is derived from the ROM), no DSi dump, no extracted assets, no box art.
  The player supplies their own dumps; the launcher verifies them by hash.
* **The cartridge image is never modified.** "Removing" A Link to the Past
  means *never booting it*, not cutting it out of the ROM (the two games share
  one binary and one engine; cutting would only break things).
* **Generated code is never hand-edited.** Fixes go into `game.toml`, the
  symbol files, or game-owned hooks in `src/`, then the code is regenerated.

## 1. The base: static recompilation with GBARecomp ✅/🔧

| Step | Status |
|---|---|
| ROM identified: USA *A Link to the Past & Four Swords*, game code `AZLE`, SHA-1 `a272055a…9161` | ✅ |
| BIOS verified (SHA-1 `300c20df…3492`, the one GBARecomp expects) | ✅ |
| Save hardware identified: 64 Kbit EEPROM (`EEPROM_V122` at `0x08427298`) | ✅ |
| `game.toml` written. Code lives in `0x08000000–0x0813FFFF`; the rest is data. The ahead-of-time pointer-table scan is off for now because over this ROM it needs more than 6 GB of RAM | ✅ |
| Whole ROM generated and compiled into a native host | ✅ |
| Cold boot → BIOS → Nintendo/Capcom logos → file-select screen (frame ~900) | ✅ |
| Static coverage of the Four Swords code paths (no interpreter fallbacks) | 📋 |

GBARecomp translates the ARM7TDMI code to C++ and links it against a modeled
GBA (PPU, audio, DMA, timers, EEPROM, serial port). Code the analyzer misses is
interpreted on first use and cached natively, so the game is playable while
coverage is completed.

Useful reference: *The Minish Cap* was made by the same studio (Capcom /
Flagship) right after Four Swords and shares a lot of engine design. The
[zeldaret/tmc](https://github.com/zeldaret/tmc) decompilation and
[MinishCapRecomp](https://github.com/mstan/MinishCapRecomp) are the closest
references for naming functions and structures. Only *names and addresses*
may be imported, never decompiled source.

## 2. Boot straight into Four Swords ✅ (launcher toggle pending)

On the cartridge, the player first picks a save file ("CHOOSE A FILE"), then
chooses between *A Link to the Past* and *Four Swords*.

**How the cartridge does it** (found with the TCP debugger, 22 Oct 2026):

| Address | What |
|---|---|
| `0x03006D10` (u8) | Current game mode; the main loop at `0x0800B1B2` calls `game_mode_handlers[mode]` (table `0x0842731C`) every frame |
| `0x03005050` (u8) | Sub-state of the current mode |
| `0x0800B5EC` | `set_game_mode(r0)`: writes the mode and clears the sub-states |
| mode 8 / 6 / 9 / 13 | File select / "CHOOSE A GAME" (`0x0803074C`) / Four Swords / A Link to the Past |
| `0x02016D62` (u8) | Cursor on "CHOOSE A GAME": 0 = LttP, 1 = Four Swords |
| `0x08030E0C` | `start_four_swords`: initialises Four Swords and calls `set_game_mode(9)` |

After a file is picked, file select calls `set_game_mode(6)`. On "CHOOSE A
GAME", picking Four Swords calls `start_four_swords` when more than one GBA is
linked; with one GBA it first shows a "This is a Multi-Pak multiplayer game"
notice, and pressing A through it still starts the Four Swords intro.

**Implementation:** `src/fs_boot.cpp` hooks the mode-6 handler `0x0803074C`
(declared as a `[[mod_function_hook]]` in `game.toml`). On its first frame the
handler becomes a tail call to `start_four_swords`, so picking a save file goes
straight to the Four Swords intro on every virtual GBA. `FSR_STOCK_MENU=1`
disables the hook to show the stock screen; a launcher option is still to do.

The first version hooked `set_game_mode` instead. A review before merging found
that it missed one way into mode 6: `AgbMain` (`0x0800B084`) calls
`0x08068108` at boot. If IWRAM holds a handoff marker (`0x54463453` at
`0x03000000` plus a 7-byte string), left there by a soft reset, it writes
mode 6 inline (`0x0803072C`) without calling `set_game_mode`. A cold boot never
has the marker. Hooking the handler covers every path; the inline entry was
checked by writing mode 6 / sub-state 0 over TCP on the file-select screen,
which started the Four Swords intro.

**Static coverage needed for this:** the mode tables are only reached through
function pointers, so they are declared as `[[jump_table]]`s in `game.toml`.
Seeding them exposed a recompiler problem: unbounded ("BX walked")
auto-detected jump tables were sized past their end, seeding ARM "functions"
in data that ran into the ROM's `0xFF` padding (~490k functions, ~20 GB of
RAM). `tools/audit_jump_tables.py` trims them; its output is the overlay
`symbols/AZLE_symbols.toml`. Result: about 33,000 functions (33,465 with all
the M2 seeds), generated in ~1 min.
This should also be fixed upstream.

**Is the tail call safe?** `start_four_swords` does not read `r0`–`r3`: its
first instruction after `push {lr}` is `bl 0x0800BED8`, which writes `r0` and
`r1` before reading them. So it does not matter that the hook enters it with
whatever the main loop left in `r0` instead of the link count the stock path
leaves there. These paths enter mode 6; the hook changes all of them:

| Entry | Context | Effect of the hook |
|---|---|---|
| `0x0800F87A` `set_game_mode(6)` | File select, after a file is picked | Intended: straight to Four Swords |
| `0x0803003E` `set_game_mode(6)` | Mode-5 sub-state (table `0x084278DC`), re-initialises and returns to "CHOOSE A GAME" | Goes back into Four Swords instead (fine for a Four Swords-only build) |
| `0x080310A6` `set_game_mode(6)` | Multi-Pak notice sub-state (table `0x08427980`), right after its own `start_four_swords` call | Unreachable while the hook is on: the mode-6 sub-states never run |
| `0x0803072C` inline write | `AgbMain` after a soft reset with the IWRAM handoff marker | Straight to Four Swords |

**Lobby reached and stable** (22 Oct 2026, Windows, headless). Input was
replayed with `GBARECOMP_INPUT_REPLAY` (create a file, pick it, press A every
40 frames until frame 20000), then the game idled to frame 40000. Through the
whole intro (Zelda, Vaati, the four Links) it reaches the Four Swords title with
"Linking with other systems… Please wait a moment." at mode 9, sub-state 2,
and stays there: no aborts, call-return stack depth 0 at frames 3000, 8000,
20000 and 40000, and A/B/START at the lobby change nothing.

**The "evicted 511 host-less call-return entries" warning** was a real leak
that ended in `generated call-return stack overflow` (abort) during the intro.
The runtime pushes a return address on every `BL` and pops it when the callee
returns. Savestates showed the stack filling with `0x08134A66` and
`0x08134A7A`, the return addresses of two m4a veneers that call
`*(0x02031AB8)` / `*(0x02031ABC)`. Those are entries 34/35 (0-based) of the
m4a sound driver's jump table, whose RAM copy starts at `0x02031A30`, so the
finder never saw the targets. The whole driver ran in the self-heal interpreter bridge, mixed
with native veneers, and those returns were never popped. The PC in the
warning (`0x08009476`, later `0x08034FE8`) is just whichever call was being
pushed when the stack filled. The same mix also made the bridge abort on the
IWRAM ARM routine `0x03005AE0` (copied from `0x080008A8`) as soon as sound
effects played. The leak came before the hook: savestates from the original
build already had 80 entries.

Fix in `game.toml`: the m4a jump table (`0x083C2654`, 36 entries), the IRQ
handler table (`0x08427360`, 12 entries, DMA-copied to `0x03000B70` by
`0x0800B6D0`; the VBlank entry before it points to EWRAM code and is left out),
`m4aSoundMain` (`0x081346FC`), `SoundMain` (`0x081339D4`), `MPlayMain`
(`0x08134074`), `0x0800B7FC`, a `[[code_copy]]` plus `[[extra_func]]` for
`0x03005AE0`, and the callback group at `0x0842757C` (3 entries). After that,
no ROM address is bridged on the Four Swords path (checked with a clean miss
log over the 40000-frame run). The stock A Link to the Past path still bridges
many ROM functions; that game is out of scope.

**Testing note:** stepping frame by frame over TCP (`run_frames`) exposed
these bridge problems sooner than free running, because each step ends at an
arbitrary PC. For long runs, prefer `--frames N` with `GBARECOMP_INPUT_REPLAY`
(lines `frame,0xKEYINPUT`) and `--dump-png` / `--dump-state`.

**Solved in M3 (section 9):** the Thumb code in IWRAM at
`0x03006D18`–`0x03006E96` is the m4a sound driver's `SoundMainRAM`, now a
`[[code_copy]]`; single player is fully static.

## 3. Single player like the Anniversary Edition 📋

**What the DSi Anniversary Edition does:** two Links instead of four on the
two-player maps. The second Link follows the leader; L/R switches which Link
you control (the other one sits down and can be picked up); a whistle (X)
recalls the other Link and gives control back to the green one. Block puzzles
that need several Links are assisted automatically.

**Why the GBA game cannot do this on its own:** every player in Four Swords is
a separate GBA with its own copy of the game, kept in step through the link
cable. The game refuses to start an adventure with one console.

**Plan — a local "virtual party":**

1. Start a *local* session with **two virtual GBAs connected by the emulated
   cable**, in the same process. GBARecomp already runs several `GbaInstance`s
   on one shared timeline with a cable hub (`GbaLinkHub`) for netplay; single
   player reuses this machinery without any network.
2. Show only the screen of the Link you are controlling.
3. An **input router** decides what each virtual GBA receives each frame:
   * the controlled Link gets your controller;
   * the other Link gets a *follow controller*: inputs computed from both
     Links' positions read from RAM (walk toward the leader, stop when close).
4. **Swap (L/R):** exchange who gets the real controller and switch the visible
   screen. **Whistle:** teleport/recall behavior, implemented by driving the
   follower or, if needed, a narrow game-owned hook.
5. Puzzle assistance (two-Link block pushes, Nokkun/Hikkun): detect the
   situation from game state and have the follower mirror the push.

Steps 1–4 only need the RAM addresses of the player objects, which is ordinary
reverse-engineering work. Step 5 is the hardest and comes last. Medals and
save behavior stay as the GBA game defines them.

## 4. Online multiplayer, 2 to 4 players 🔧

GBARecomp's netplay already supports **2–4 seats**, with delay-sync or
rollback (delay-sync is the default for 3–4 players), LAN or Internet via a
UDP relay, and session checkpoints. `src/main.cpp` sets `max_players = 4`.

**Why this is not "a link cable over the Internet":** sending link-cable
transfers through the network would make every serial exchange wait for the
ping, and the game would stutter or desync. Instead, **every player's PC runs
all the virtual GBAs** of the match, connected by an emulated cable *locally*.
Only controller inputs cross the network. Every PC computes the exact same
result, so the game's own multiplayer code works unmodified and latency is
handled by input delay or rollback.

| Step | Status |
|---|---|
| Netplay compiled in, 4 seats allowed | ✅ (code) |
| Verify Four Swords' serial protocol on `GbaLinkHub` (2 consoles, local) | ✅ (section 9) |
| 3 and 4 consoles, local | ✅ (section 10) |
| Online 2 players, then 3–4 | 📋 |
| Every virtual GBA boots directly into Four Swords (section 2) | ✅ (sections 9–10) |

Each player needs their own verified ROM and BIOS, just as each player
needed their own cartridge in 2002.

## 5. Anniversary Edition content 🔬

The Anniversary Edition added the **Realm of Memories** (areas based on *The
Legend of Zelda*, *A Link to the Past* and *Link's Awakening*) and the
**Hero's Trial** (harder versions of the stages).

**Honest status: this may not be possible.** The Anniversary Edition is a
DSiWare program for the Nintendo DS's ARM9/ARM7 CPUs, not GBA code, so
GBARecomp cannot recompile it and none of its code can be reused. What *might*
be possible:

1. Research: study, from the player's own DSi dump, whether the new stages are
   stored as data (room layouts, tilesets, object placement) in a format close
   to the GBA game's.
2. If they are: a converter that runs **on the player's machine at launch**,
   reads their DSi dump and builds the extra stages as a mod (`.gbamod`) for the
   GBA engine. Nothing from the DSi version would ever be distributed.
3. Hero's Trial is mostly harder versions of existing stages; parts of it may be
   rebuildable as data tweaks even without the DSi dump.

If the research shows that the formats are unrelated, this goal is dropped and
documented as such.

## 6. Launcher 🔧

The launcher is GBARecomp's shared **recomp-ui** launcher (Dear ImGui), already
wired in `CMakeLists.txt`:

* asks for the **USA ROM** and the **GBA BIOS**, checks SHA-1 and remembers them
  (since 30 Nov 2026 the default build asks for the ROM only, section 8.2);
* settings (video, audio, controls) and the **Netplay** tab (host/join, 2–4 players);
* **Local play** (split screen, section 10) and **Netplay** ✅, reached from the
  Sala Home page since 28 Nov 2026 (section 12; in the local multiplayer beta
  Netplay and single player show "Coming Soon"); 📋 "Single player (Anniversary
  style)";
* 🔬 an optional **DSi Anniversary Edition** field, only if section 5 proves feasible.

## 7. Milestones

1. **M1 — Boots:** native build reaches the cartridge's game-select screen.
2. **M2 — Four Swords direct boot** and a stable single-console Four Swords lobby.
3. **M3 — Local 2-console** session through the emulated cable (proves the protocol). ✅ in one process (section 9); netplay path pending. Local split-screen play for 2–4 players: section 10.
4. **M4 — Anniversary-style single player** (follow, swap, whistle).
5. **M5 — Online 2 players**, then **3–4**.
6. **M6 — Research on Anniversary content** (go / no-go).

Between M2 and M3 come the items in section 8: saves in 3 slots, no BIOS for
the player, and the Ship of Harkinian-style interface.

## 8. Work plan after M2 (priority order)

These three items come before M3, in this order.

### 8.1 Saves in 3 slots ✅ (upstream patch pending)

**Problem:** when the player leaves Four Swords, the game goes back to mode 6
("CHOOSE A GAME"), and the direct-boot hook (section 2, now on the mode-6
handler `0x0803074C`) sends it straight back into Four Swords. There is no way
out.

**Decided model:** one `.sav` file. The cartridge's 3 original file slots are
the launcher's 3 saves (*amended 1 Dec 2026: a fourth file, below*). No extra save format, and a `.sav` stays usable in any
emulator.

Reverse engineering needed:

1. Layout of the slots in the EEPROM (64 Kbit, 8 KiB): offset and size of each
   slot, the file name, the "slot in use" flag and the checksum (algorithm and
   range covered).
2. The routine that loads a slot in file select (mode 8), so the launcher's
   choice can be applied without showing "CHOOSE A FILE".
3. The mode Four Swords asks for when it exits, so "Quit to menu" can return to
   the launcher instead of looping.
4. The file name: maximum length and allowed characters (the game's own
   character table).

Result:

* The launcher shows the 3 slots with their names, and can create, rename and
  delete them. The launcher name **is** the in-game file name.
* Picking a slot boots straight into Four Swords, with no "CHOOSE A FILE".
* "Quit to menu" goes back to the launcher.

**Findings (23 Oct 2026):**

*EEPROM layout.* The `.sav` stores each 8-byte EEPROM block byte-reversed; the
offsets below are in game order. A descriptor table at `0x0814C654` (8
entries, 12 bytes: size, status header A, header B, data A, data B) drives
every access. Each copy is written at its offset and again at `+0x1000`;
copy B is used only when writing A fails.

| Entry | Size | Header A / B | Data A / B | Content |
|---|---|---|---|---|
| 0–2 | `0x480` | `0x40`, `0x50`, `0x60` | `0x100`, `0x600`, `0xB00` | A Link to the Past part of files 1–3 |
| 3 | `0x20` | — | `0x000` | cartridge signature string |
| 4–6 | `0x40` | `0x70/0x80`, `0x90/0xA0`, `0xB0/0xC0` | `0x580/0x5C0`, `0xA80/0xAC0`, `0xF80/0xFC0` | Four Swords file headers |
| 7 | `0x10` | `0x20/0x30` | `0x0E0/0x0F0` | system block, loaded to `0x03000000` |

A status header is `u16 sum, u16 -sum, u32 signature`: `S4FT` = valid, `INIT`
= empty, `DelF` = erased (both with `0xFFFF 0xFFFF`). The checksum
(`0x080679B0`) adds every `u16` XOR the number of bytes left, over the
signature and then the data; a valid header with a sum of 0 does not exist for the
game (*zero checksum*, below). File header: `+0x04` = `0x11`, `+0x08` name (6
bytes, zero-padded), `+0x24`/`+0x25` = 1 on a new file, `+0x3F` = 3. A slot is
in use when it loads and its name is not empty (`0x080111F8`). Creating a file
resets the A Link to the Past part to `INIT`; erasing writes `DelF` to both
parts and leaves the data. The two games share the 3 files, so erasing one
erases its A Link to the Past progress too, as on the cartridge. Code:
`0x08067940`–`0x080681D0` (EEPROM), `0x080111F8`–`0x08011476` (slots; RAM
copy of the headers at `0x0200B250 + i*0x40`).

*Name.* At most 6 characters, Windows-1252: `A–Z a–z 0–9`, space,
`' - : ! ? , .`, `À Â Ä Æ Ç È É Ê Ë Ì Î Ï Ð Ñ Ò Ô Ö Œ Ù Û Ü` and their
lower-case forms (mapped by typing every cell of "ENTER A NAME").

*System block (`0x03000000`, entry 7).* `S4FT`, `[4]` = current file,
`[5]`–`[8]` settings, `[9]` name length and `[10..15]` the name Four Swords
uses. After a soft reset with `GoGameS` at `[9]`, `AgbMain` (`0x08068108`)
skips file select and enters mode 6 directly (`0x0803072C`). Mode 6
sub-state 0 (`0x080308F8`) reloads file `[4]` (`0x08011418`) and copies its
name into the block (`0x080681D0`).

*Implemented.* `src/fs_save.{h,cpp}` reads and edits the `.sav` exactly like
the game (tested by `tests/fs_save_test.cpp` against saves the game wrote;
`Image::blank()` matches a first-boot save byte for byte, taking the fixed
strings from the player's ROM). `--slot 1-3` boots a file directly: a hook on
the screen reset `0x0800BED8`, filtered to AgbMain's call, sets `[4]` and the
same mode bytes as `0x0803072C`. The mode-6 hook now lets sub-state 0 run
before starting Four Swords; until now Four Swords started with the default
name "LINK" when file select was skipped. Checked: `--slot 2` reaches the Four
Swords intro at frame 300 (file select took ~900) with the right name in the
system block, and the lobby at frame 20000 with call-stack depth 0, on both
the `--slot` and the file-select paths.

*Exit.* Four Swords leaves through sub-state 7 (`0x08030018`) of the table at
`0x084278C0` (used at `0x0802FB20`; sub-state 6 returns to mode 9): it waits
for the fade, resets the screen and calls `set_game_mode(6)` (`0x0803003E`).
Mode 9 sub-state 2 (`0x0802FAEC`, table `0x08427830`) dispatches those lobby
steps by `0x03000BFC`. With one GBA no key leaves the lobby, but writing 7 to
`0x03000BFC` there reproduces the quit.

A hook on `0x08030018` acts once the fade flag `0x03000520` is clear. With
`--slot` it calls `gbarecomp::request_quit()`: the run loop stops at the frame
boundary and `run_game()` exits normally, flushing the `.sav` (it is written
when writes settle and on shutdown, so leaving the process from a hook could
lose a save). Without `--slot` it disables the direct-boot hook, so the stock
"CHOOSE A GAME" appears instead of a loop. `request_quit()` is a local
GBARecomp patch (`patches/gbarecomp/0001-runtime-request-quit.patch`, written
as the upstream PR; see `patches/README.md`). Checked from a lobby savestate
with step 7 forced: `--slot` ends with exit code 0 in that frame; without it
the game shows "CHOOSE A GAME".

*Launcher screen (23 Oct 2026).* After the recomp-ui launcher's **Play**,
`src/fs_slots_ui.cpp` opens a file screen: the 3 files with their names, and
**New file**, **Rename**, **Erase** (with a warning that A Link to the Past
progress in that file goes too) and **Play**; **Back** or Esc returns to the
launcher. It is the game's own small SDL2 + OpenGL + Dear ImGui window,
compiled into `game_launcher_ui` against recomp-ui's ImGui and painted with the
launcher's GBA theme and fonts, so recomp-ui needs no change. Names are typed
or picked from a grid of the 112 characters of "ENTER A NAME"
(`fsr::save::name_characters()`); characters off the grid never reach the
field and the field stops at 6. Every edit goes through `fs_save` and is
stored at once (atomic rename). With no `.sav` yet, the first file starts
from `Image::blank()` built from the ROM the launcher verified. The `.sav` is
the one `run_game()` will use: `--save-path`, else game.toml's
`saves/four_swords_usa.sav` next to the `.toml`, else (changed 2 Dec 2026)
`saves\four_swords_usa.sav` inside the program's folder; before, the ROM's name with
`.sav` beside the ROM. A save left beside the ROM by an earlier build is not read or
moved. File 4 is `<save>.file4.sav`. The folder is created when first needed; if it
cannot be written, the Local page shows the path and the reason and disables Start,
and a failure during play goes to the window title and the unsaved dialog.

`main()` loops: launcher → file screen → `run_game()` with that file (same
path as `--slot`). When the session ends because the player quit Four Swords
(`fsr::quit_to_menu()`), the loop opens the launcher again (forced with
`--launcher`, so it also appears with "Skip launcher on boot" set). Closing a
window still quits the program. `run_game()` supports being called again in
the same process (it resets its per-run hooks on entry). The file screen and
the loop are skipped in the same cases as the launcher (headless and scripted
runs, explicit `--rom`, `--no-launcher`, `GBARECOMP_NO_LAUNCHER=1`) and for
netplay sessions; an explicit `--slot` keeps ending the program on quit.

Checked on Windows with the windowed build and a fresh scratch `.sav`: create
(typed letters, a grid "É", an off-grid key ignored, the 7th character
refused), rename, erase, play file 2 (Four Swords intro with no "CHOOSE A
FILE"; `0x03000004` = 1 and the name in the system block), quit from the lobby
(savestate with step 7 forced) back to the launcher, a second full round in the
same process, and closing the launcher ends the process. `fs_save_test`
passes; headless `--slot` with the quit still exits with code 0.

**Still to do:** sending the `request_quit()` patch upstream; checking the
real quit with two GBAs (M3).

**A fourth file (1 Dec 2026).** The maintainer asked for four saves.

*Where the limit of three is.* In the format and in the game, not only in the
launcher: the descriptor table above has exactly three file entries of each kind
and the system block; with the status headers they fill the first `0x1000` bytes
of the 8 KiB EEPROM (free: `0x0D0`-`0x0DF`) and the second half is their mirror,
so there is no room for another `0x480` + `0x40` file. The system block's current
file selects descriptors *i* and 4+*i*: a fourth index would land on the system
block's own descriptor. The game was not changed.

*Model.* Files 1-3 stay in the cartridge's `.sav`, in its format. File 4 is a
second `.sav` of the same format next to it, `<name>.file4.sav`, using only its
first slot (`fsr::save::place()` in `src/fs_save.cpp`). The main `.sav` is never
written for file 4; another emulator sees files 1-3, and can open the second file
as a cartridge save with one file in it. Copying or backing up saves must take
both. Create, rename and erase are the same writes as for the others (erase marks
`DelF`; the second file is not deleted). A second file that cannot be read
disables its row and is never replaced. In local play the GBA that plays file 4
boots from that `.sav` and only its first slot is merged back; sessions keep it as
`start.file4.sav` and `fsr_local_last.file4.sav`, the names a replay looks for.
Cards, the `--local` list (1-4) and the default assignment offer the four. **One
player (`--slot`, and Play on the files page) stays with files 1-3**; single
player is closed in the alpha. The launcher's original panel (import or clear the
save) acts on the main `.sav` only. At 800x600 the rows of the files page give up
height so that four fit.

**Checked (1 Dec 2026, Windows).** Build; nine `fs_` tests, `fs_save` now covering
the second file and that the main `.sav` stays byte for byte. On a copy of the
maintainer's save, launcher hidden, clicks: files 2 and 3 added (three in use),
file 4 created, renamed, chosen on each of the four cards, the main `.sav`
identical throughout. Four linked sessions of 1200 frames (video driver `dummy`,
no audio): files 4,1,2,3 with a **temporary test hook standing in for a game
save** (it renames a file in that GBA's own EEPROM; the normal merge takes it from
there), once for file 4 and once for file 1; a new process with files 1,2,3,4 read
the new names in the games' own memory (system block), so file 4 came back; after
erasing file 4 on the files page, files 1-3 were identical byte for byte, reopened
and played, and `--local` refused file 4; a session with the clean build left both
files unchanged. Hook removed. Evidence: `local/prueba-cuarta/` (not in the
repository).

**Not checked:** the game writing its own progress into file 4 (no stage was
played); Start from the launcher into a session with file 4 (sessions were started
with `--local`); a person; a physical controller; the standalone files screen;
one player; a damaged second file in the program (unit and code reading only for
the rest); Linux. No independent review.

**Zero checksum: the game drops the file (found and fixed 1 Dec 2026).** A file
whose header checksum came out as exactly `0x0000` loaded in the launcher but the
game rejected it when it booted from that save, and local play merged that back, so
the file disappeared. Seen with a file named `Dos` created in the launcher:
signature part `0x889B` + data `0x7765` = `0x10000`. Same result in slot 2 and in
slot 3, with the build before file 4 too; the same file renamed `Duo` (`0x0614`)
survived.

*Cause* (read on 1 Dec 2026 in the recompiled save routines, with the maintainer's
permission for those only). The header status routine `0x08067F28` takes an `S4FT`
header only when `sum + -sum`, added as 32 bits, is `0x10000`; with a sum of 0 both
fields are 0, so the header is neither valid nor `INIT`/`DelF` (those need
`0xFFFF` in both). The check against the data (`0x08067E18`) would accept it. The
write routine (`0x08067BBC`) stores any sum, 0 included, so by that code the game
itself can write a file it then refuses; not tried on hardware or on the game's
name screen. When it refuses a file at boot, the game marks **both** parts of that
file `INIT`, Four Swords and A Link to the Past, and leaves both data blocks
(observed with an invented A Link to the Past part).

*Fix* (`src/fs_save.cpp`):

* Every header written by the product avoids a sum of 0: byte `+0x0F` of the data
  is changed first, which always gives another sum (`Dos`: `0x0100`). In a file
  header that is the second zero after a 6-character name field, so the name stays
  as chosen and stays terminated; renaming writes the whole name field again. In
  the system block it is the last name byte, which the game copies again from the
  file at boot (not exercised: no system block with a sum of 0 has occurred). The
  format is unchanged, but the game's own name screen never sets that byte.
  Nothing had to be refused.
* Loading recovers, in memory, a file (or system block) the game would lose: a
  header still `S4FT` with 0/0, or a file header already `INIT` over named data
  whose sum is 0. Erased files (`DelF`) are left alone.
* The disk changes only with the next write, and the `.sav` as it was is first
  copied to `<name>.before-repair.sav` (`-2`, `-3`… if taken); if the copy fails
  nothing is written. The new bytes go to `<name>.sav.tmp`, which is flushed and
  closed; the `.sav` is replaced only if that succeeded (2 Dec 2026: the close was
  not checked before, found by review; now removed on failure). In a local
  session a failed write keeps the progress, asks again after the next quiet
  moment, and shows one notice (window title and the pause menu's header) until
  it is saved; unit-tested at `store()` (forced backup and close failures, an
  unusable temporary file). A GBA whose EEPROM cannot be read keeps its pending
  mark too. Leaving (pause menu or closing the window) while it still fails opens
  a dialog with Retry (in focus) and Leave without saving; Escape does not close
  it. A failed `store()` removes only the backup it made. Test aid
  `FSR_LOCAL_SAVE_TEST` (`change=P:FRAME:NAME;read=A-B;write=A-B`, see
  `src/fs_local.cpp`); a real session was checked on 2 Dec 2026 with it and with a
  real cause (a non-empty folder named `<save>.tmp`): retry after the cause went,
  dialog, Retry, Leave without saving. Not checked with a person, a physical
  controller, four players or 16:9. `--slot` and Play write the recovery before booting, since
  the game reads the file on disk. The files page shows a notice in English or
  Spanish; the local session log records it.
* A GBA that hands back a file with a sum of 0 during a merge (the game's own
  write) is recovered the same way (unit test only).

*Limit:* the A Link to the Past header of an already dropped file is **not**
restored. A new file created over an erased one also leaves old data under `INIT`,
so whether that part was in use cannot be told. Its data stays byte for byte. A
file recovered before the game boots it keeps that part untouched.

**Checked (1 Dec 2026, Windows).** Build; nine `fs_` tests, `fs_save` now covering
`Dos` created and renamed in every slot and in file 4, both affected states, the
kept copy, the merge, an erased file, and every two-character name of the grid. On
copies, launcher hidden, clicks: `Dos` created in the four files; the four renamed
to `D` and back to `Dos`; the recovery notice at 800×600 in both languages without
any write; one rename on an affected save wrote the recovery and kept the old save.
The game: a four-player session with the four `Dos` files left both `.sav` files
identical; with `--slot --bios-skip-intro` over TCP the system block and the loaded
header held `Dos` for files 1–3 and file 4. Control: the previous build on an
affected save loaded an empty name and marked the file `INIT`; the new one loaded
`Dos` from that dropped save. Local sessions on both affected states booted and
wrote nothing. From the launcher, Local play → file 4 and a guest → Start, to the
lobby and B twice back: both `.sav` files byte for byte unchanged. Evidence:
`local/prueba-dos/` (not in the repository).

**Not checked:** the game writing progress into a **recovered** file (the
maintainer's test below wrote it into an **adjusted** one); a physical controller
on a session of that kind, other than the maintainer's; another emulator or
hardware reading such a file; Linux. No independent review.

**Maintainer's test of file 4 (1 Dec 2026).** The maintainer reported that **P1's
progress was kept after closing and reopening, and that the guest did not save**,
as expected. Copy `local/prueba-dos/jugar/` (not in the repository): build
`385e6533…`, the maintainer's settings, files 1 `A`, 2 and 3 `Dos` in the `.sav` and
file 4 `Dos` in `.file4.sav`, all started from the launcher (Local play). Read from
its eight sessions and the files, 1 Dec 2026:

* **The first real progress write seen in this project.** Session `22-47-44`
  (file 4 and a guest, two Xbox 360 controllers, keyboard to nobody, 55,525 frames,
  about 15 minutes): stage 3, floors 0 to 3 (mode 2, then mode 7, then mode 5),
  `player 1 saved file 4` between frames 53,400 and 54,000, and both players in
  mode 2, stage 4 at frame 54,600; left by the pause menu at 55,525. The log fits
  a stage finished and the next one started; the report does not say which stage.
* Reopened twice (`23-03-26`, 2,909 frames; `23-07-19`, 1,713 frames; file 4 and a
  guest): lobby (mode 9), and mode 5 at frame 1,200 of the second; no write; left
  by the pause menu each time. The start copy of those sessions is the saved file.
* **Files.** The main `.sav` (files 1–3) is byte for byte the initial one
  (`efa17c68…`). File 4 changed (`b95eac53…` to `83369e83…`): the header sum
  `0x0100` to `0xC90C`, and six runs of bytes in the file's data (`+0x05–06`,
  `+0x10–11`, `+0x14–15`, `+0x18`, `+0x1C–1D`, `+0x20–21` of its 0x40 header), the
  same in both mirrors; the name, the A Link to the Past part and the system block
  did not change. **The game kept byte `+0x0F` = `0x01`** (the fix's spare byte)
  through its own write, in this one write. No `.before-repair.sav` was made (no
  recovery was needed).
* The guest (P2) saved nothing, and files 1–3 were not played: the earlier session
  `14-57-48`, started with the default files 1 and 2 (the player had not changed
  them), played 8,095 frames in stage 4, floor 1 and left by the pause menu with no
  save and the `.sav` unchanged.
* Not reported: **sound** (the copy's volume ends at 20; not said whether it was
  heard), which stage was finished, and what the stage select showed on reopening.
  The Windows controller names alternated between sessions (P1 was
  `Controller (XBOX 360 For Windows)` or `Xbox 360 Controller`); both worked.

### 8.2 No BIOS needed by the player ✅ (replacement BIOS, 30 Nov 2026)

**Maintainer's priority (30 Nov 2026):** the alpha must play local multiplayer
with only the player's ROM; other work is paused until then.

**Why the build asked for a BIOS.** The engine links the recompiled code of the
developer's retail BIOS and also loads the 16 KB image at run time (data reads,
SHA-1 gate); the launcher's GBA profile requires that file, and local play takes
the netplay launch route, which accepted only the retail image. So that
executable also held code recompiled from Nintendo's BIOS. *Use OpenBIOS* in the
launcher's dialog provides nothing for GBA (the dialog is written for another
console): it clears the chosen path.

**What the engine offered, and why it was not used.** At the pinned revision, the
opt-in HLE covers math, copy and decompression calls and a boot skip;
`IntrWait` (`0x04`), `VBlankIntrWait` (`0x05`) and the IRQ vector (`0x18`) still
run in the recompiled BIOS. Upstream added native providers for those (commits
`0d03fb7`, `e131b61`, `d4ff64d`, 24 Nov 2026, 264 commits ahead of the pin), but
they are switched off during linked sessions (`native_service_window_allowed()`
in upstream's `runtime_bus_bridge.cpp`; read in the code, not built), and local
multiplayer is a linked session. This cartridge calls `0x00`, `0x01`, `0x03`,
`0x04`, `0x05`, `0x06`, `0x08`, `0x0B`, `0x0C`, `0x0F`, `0x11`, `0x12` and `0x19`
(the call sites in `generated/`; calls from code copied to RAM would not show).

**Solution.** A freely licensed replacement BIOS,
[Cult-of-GBA/BIOS](https://github.com/Cult-of-GBA/BIOS) (MIT, in
`third_party/cultofgba_bios/` with its [provenance](../third_party/cultofgba_bios/PROVENANCE.md)),
recompiled like the retail one, so CPU, interrupts and linked sessions run as
before.

* `tools/regen_bios.ps1` / `.sh` writes `generated_bios_open/` (not committed).
  `recompile.toml` names the entries the finder misses: the interrupt handler's
  return (`0x120`) and `CpuSet`'s four loops (`0x268`–`0x2B0`).
* `-DFSR_FREE_BIOS=ON` (default) links that code, builds the image into the
  executable (`src/fs_bios.*`) and copies the licence to `licenses/` beside it.
  `OFF` is the reference build with the developer's retail BIOS.
* Engine patch `0008`: with a built-in image no BIOS file is asked for, read or
  remembered (`--bios`, `[bios].path`, `bios.cfg`), the launcher has no BIOS row,
  and the launch route accepts the image.
* The session log names the BIOS and its SHA-1.
* Upstream's boot screen (`CULT-GBA`, its authors' names) is shown at start.

**Checked (30 Nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`).**

* Build; the eight `fs_` tests; patches 0001–0008 on clean pinned sources give the
  files in use. The executable has the replacement's code and image, and the
  retail-only function names checked are absent.
* Probe, guests: this morning's recorded inputs reached a stage with two GBAs; P1
  and P2 then moved one at a time and both pictures agreed. Scripted walks with 2,
  3 and 4 players, 18,000 frames each, ended in the stage with no missing native
  entry. A+B+Select+Start on P1 in a stage went back to the story screens.
* A clean folder outside the project (executable, `assets/`, `licenses/`; no
  BIOS, `.cfg`, `.ini` or `game.toml`), launcher hidden and scripted, the file
  dialog answered by gdb, physical controllers hidden, no audio: Local play → Game
  files (*Choose your game ROM first*, no BIOS row) → ROM → Local play → Start.
  A visible window, fed by `FSR_LOCAL_INPUTS`, reached a stage (mode 2, stage 4)
  by frame 1800; between frames 3000 and 3600 P1's camera went from 355,739 to
  316,747 and P2's from 400,744 to 447,747; the window's picture shows both apart.
  A record of every file opened shows no BIOS image: the only name with *bios* is
  `bios.cfg` in that folder, which does not exist.
* Reopening it: the ROM is remembered and Local play opens. A second folder with
  the repository's `game.toml` and a `bios.cfg` naming a junk file also opens
  Local play, never opens the junk file and has no BIOS row (Start not pressed).

**Not checked:** a person playing with a real keyboard or controllers; **sound**
(every run was muted; in the replacement `SoundBias`, the only sound call in the
list above, is empty, and so are `SoundDriverMode`, `SoundDriverMain`,
`SoundChannelClear` and others, while `SoundDriverInit`, the VSync calls and
`MidiKey2Freq` have code; corrected 30 Nov 2026, this said all the sound-driver
calls were empty); a frame-by-frame comparison with the retail BIOS; bosses, a
stage finished, the game writing its save, 16:9 and the pause menu on this build;
that `bios.bin` matches its sources (not rebuilt); a Linux build; the `OFF`
build; a machine without MSYS2. No independent review.

**Maintainer's acceptance (30 Nov 2026).** The maintainer considers the goal met,
local play with only the player's ROM, and has noticed no faults so far; the
report does not say what was tried. **Pending checks of this build:** sound, a
stage finished, and the game saving.

**Distribution (maintainer, 30 Nov 2026).** Keep `licenses/` beside the
executable. Leave out the old reference executable
(`local/prueba-sinbios/referencia/`), which holds code recompiled from
Nintendo's BIOS, and any `FSR_FREE_BIOS=OFF` build. There is no packaging
script, so nothing enforces this.

**Provenance of the launcher pictures, and what the executable contains (2 Dec 2026;
read-only check, nothing run; maintainer's request, to decide how to distribute the
alpha).** *Pictures,* recomp-ui at `7c635c6` (`coverage-20261018-13-g7c635c6`). The files
in `assets/` are not modified in the working tree, and the copies in candidate 2 are
byte-identical to them (SHA-256 compared). recomp-ui's `LICENSE` is MIT, Copyright (c)
2026 Matthew Stanley; its `assets/common/img/NOTICE.md` covers only `flags.png`.

| File | Source of the attribution | Status |
|---|---|---|
| `brand_mark.tga` (496x355) | Added in `9458157` (Matthew Stanley, 16 Jul 2026), "extracted from snesrecomp's launcher_ng". No author or licence recorded for it. Credited to recomp-ui (MIT) only because the repository is MIT. | **Unconfirmed:** who made it, and under what licence, before it came from snesrecomp |
| `verdict_ok/warn/bad/none.tga` (100x100) | Added in `3a4943d`; recomp-ui's `docs/HANDOFF.md` says the PSX pictures were converted from `psxrecomp/runtime/launcher/assets/img`. Another repository, not examined. Same MIT credit. | **Unconfirmed:** origin and licence in psxrecomp |
| `pad_gba.tga` (320x209, RGBA) | Message of `78cac4a`: "the transparent Wikimedia Commons AGB-001 photo (Evan-Amos / Vanamo Online Game Museum, public domain)". The only source is that commit message; the Commons page was not looked at and the file holds no metadata. | **Stated, not verified.** Not assessed: that it shows a Nintendo product (trademark, a separate matter) |

The trailers of these recomp-ui commits name an AI co-author; they say nothing about
who made the pixels. The credit text shipped in candidate 2 (`ASSETS-ATTRIBUTION.txt`)
already says the MIT credit is unconfirmed; it is unchanged.

*Linked into the executable.* `CMakeLists.txt` takes every `.c`/`.cpp` in `generated/`
(36 files, about 429 MB, made locally from the player's ROM by `gba_recompile`: 32
`recompiled_NNN.cpp` shards, `dispatch_table.cpp`, `symbol_map.cpp`, `recompiled.h`, a
README) into `fsr_game` and links it into `FourSwordsRecomp.exe`. In candidate 2's
executable (111,331,066 bytes) `.text` is 90,618,000 bytes and `.rdata` 13,975,008, so
the translated cartridge code is most of the file. `generated_bios_open/` (776 KB) is the
recompiled **replacement** BIOS, and `third_party/cultofgba_bios/bios.bin` (SHA-1
`756f7e25…`) is built in as bytes; both are MIT (Cult of GBA), not Nintendo's. The retail
BIOS is linked only in an `FSR_FREE_BIOS=OFF` build, which is not distributed.
*Not checked:* whether the generated code also carries data from the ROM (tables,
constants) beyond the translated instructions: that needs reading `generated/` or the
ROM, not done. The pictures of the players are read from the ROM at run time (design
intent, see `THIRD-PARTY.txt`; not re-checked here).

**Discrepancy, left open:** section 0 above and `README.md` say that no generated code
is included or will be distributed, but a distributed executable has it compiled in.
Both statements stay until the maintainer decides how to distribute (not decided; no
legal view is given here). For the option-B package (3 Dec 2026) the statement holds for the ZIP itself: see the last
section of this document. The options seen: not distributing the executable and giving
source plus build steps; distributing it after a decision on those files; or a package
in which the player makes the generated code. The embedded paths of the two build
folders in the executable are a separate, minor point (local multiplayer does not use
them, 2 Dec 2026).

**Limits.** The online runner still requires the retail image, so online play
(closed in the alpha) does not work in the default build, and the netplay build
identity does not cover the BIOS.

The earlier plan, native services without any BIOS code, is **not done** and stays
an option; upstream has done part of it:

1. HLE of `IntrWait` (`0x04`) and `VBlankIntrWait` (`0x05`): halt until the
   requested interrupt flags appear in `0x03007FF8`, then clear them, as the
   real BIOS does.
2. HLE of the interrupt vector: save registers, call the handler pointer at
   `0x03007FFC`, return, without BIOS code.
3. HLE boot (the existing boot skip) and starting with **no BIOS file at all**.
4. Two builds, selected at build time (the GBARecomp HLE policy): a
   **development** build with the real BIOS, used as the reference, and a
   **public** build with HLE only.
5. Validate frame by frame against the real BIOS (savestate and framebuffer
   comparisons over the boot and the Four Swords lobby).
6. Package it as a contribution to GBARecomp: these are engine services, not
   game-specific code.

### 8.3 Ship of Harkinian-style interface 📋

* An own start screen: **Play / Multiplayer / Options / Quit**.
* An in-game menu bar opened with **F1**.
* The room list stays; Discord sign-in stays optional.
* Original art only (no Nintendo assets, see section 0).

## 9. M3 — Two GBAs on one cable ✅ (local, one process)

**Result (23 Oct 2026):** two virtual GBAs on one `GbaLinkHub` cable, in one
process and with no network, boot from cold, link in the Four Swords lobby
and enter the same Four Swords game together (mode 2). Each GBA's buttons move
its own Link, and both screens show the same scene. The run is deterministic
(same final state hash on every run) and fully static: linked sessions have
no interpreter fallback, so every entry it reaches is native.

**Tool.** `tools/link_probe.cpp` builds `FourSwordsLinkProbe` (not built by
default: `ninja -C build FourSwordsLinkProbe`). It runs 2–4 machines on one
cable with the game's generated code and hooks, one `.sav` per machine
(read only), scripted buttons per machine, BMP captures, a trace of the mode
bytes and SIO registers, and a final whole-session state to resume from:

```sh
FourSwordsLinkProbe --rom roms/zelda_lttp_four_swords_usa.gba --bios gbarecomp/bios/gba_bios.bin \
  --save0 a.sav --save1 b.sav --slot 2 --frames 2800 --inputs tests/m3_two_gba.inputs \
  --trace 100 --shots 1700,2450,2600,2760 --out m3
```

With `tests/m3_two_gba.inputs` (A and Start in turn from frame 1500, then
GBA 1 walks right and GBA 2 walks left): Four Swords intro at frame 300,
linked lobby at ~1,700 (each GBA shows the P1 and P2 badges, "YOU" on its
own), mode 5 at ~2,000, both in the game from ~2,100–2,300; the moves at
2,500 and 2,650 appear on both screens. 2,800 frames of two GBAs take ~13 s.

**What it took:**

1. *The IWRAM code at `0x03006D18–0x03006E96` is not link code.* It is the
   m4a sound driver's `SoundMainRAM`, copied by the sound init (CpuSet at
   `0x08134692`, literals at `0x081346D8`: source `0x08133A58`, `0x400`
   bytes). Declared as a `[[code_copy]]` with its Thumb entry, its ARM body
   (`0x03006D24`) and its Thumb tail (`0x03006DA6`); single player is now
   `FULLY_STATIC` (no dispatch misses, no interpreted instructions).
2. *Other RAM code, needed once linked.* EWRAM: `0x08000318 → 0x02030950`
   (`0x40`, ARM, the cable-side IRQ code) and `0x0800C7E8 → 0x02030590`
   (`0x200`, Thumb, the VBlank handler), copied from the pool at
   `0x0800C4D0`. IWRAM: `0x08008FA4 → 0x03000530` (`0x300`),
   `0x080007C4 → 0x03000E40` (`0x100`) and `0x0800023C → 0x03006740`
   (`0xE0`), all ARM, from AgbMain's pool at `0x0800B158`. Each was checked
   byte for byte against RAM.
3. *Functions reached only through pointers in ROM data* (object and state
   descriptors such as `0x08427C28 → 0x0803DBD5`). `tools/scan_code_pointers.ps1`
   seeds every aligned data word (from `0x08138000`) that has the Thumb bit
   and points into the code to a `PUSH {…, LR}` not yet compiled: 1,354
   entries in `symbols/AZLE_data_pointers.toml`, which `tools/regen.*` load.
   Three more over-sized auto jump tables they reach were trimmed with
   `tools/audit_jump_tables.py` (now in `symbols/AZLE_symbols.toml`). The
   corpus grew from ~33,900 to ~47,150 functions.
4. *The cable handshake timing.* Both GBAs stopped at "Linking with other
   systems…" (lobby step 4). Traced on the cable: when the lobby moves from
   polled to interrupt-driven transfers, the parent starts a transfer, and
   ~5,450 cycles later its link init (`0x0800C41C`) resets SIO and
   `0x0800C576` turns on the Timer3 IRQ that drives the next transfers only
   if SIOCNT is no longer busy. The hub's two-GBA time at 115,200 bps is
   5,755 cycles (mGBA's table: 36 bits plus a ~512-cycle timeout), so the
   transfer was still busy, the timer was never enabled and nothing was sent
   again. Measured: up to 5,450 cycles works, 5,500 or more stalls. The game
   now sets 5,243 cycles (the 36 bits alone) through
   `gba::GbaLinkHub::set_multiplayer_transfer_cycles()`, a local GBARecomp
   patch (`patches/gbarecomp/0002-link-hub-transfer-time-override.patch`,
   written as the upstream PR). Emulators share the problem (a libretro mGBA
   fork has a "Four Swords link assist" option).

**Still open:**

* Root cause of the timing gap: real hardware may be faster (GBATEK does not
  give the timeout length), or the recompiled CPU may count too few cycles on
  that path. Until it is known, the override is a workaround for this game.
* The same check with the real netplay path (two processes over UDP
  loopback, then the launcher's rooms) and quitting a linked game (section
  8.1). 3–4 GBAs link with the same value: section 10.

## 10. Local multiplayer, split screen ✅ (2–4 players)

**Result (23 Oct 2026):** the file screen (section 8.1) has a **Multiplayer**
button with two choices:

* **Local:** 2, 3 or 4 players on this computer. Each player picks a file in
  use or **Guest**, and a controller by name; one player can also have the
  keyboard. The game runs that many virtual GBAs in this process on one
  `GbaLinkHub` cable, as `FourSwordsLinkProbe` does (section 9), and shows
  them in one resizable window (layout below). The audio is player 1's; the
  other GBAs' sound is dropped. Quitting Four Swords comes back to the
  launcher; closing the window quits, as in single player.
* **Online:** goes back to the launcher, whose Netplay tab has the rooms
  (section 4).

The same thing without the launcher, for testing:
`FourSwordsRecomp --local 2,guest [--save-path x.sav] game.toml` (2–4
comma-separated players, each `1`–`3` or `guest`), plus
`--local-scale fit|integer` and `--local-keyboard 1-4|none`. `src/fs_local.cpp`
is the runner. It is handed to `run_game()` as a `RunOptions::netplay` launch
with no network, so the runtime still checks the ROM, the BIOS and the window
settings first. Debug aids: `FSR_LOCAL_INPUTS` (a probe input script, added to
the live controls), `GBARECOMP_FORCE_DRAWABLE=WxH` (lay the window out as if it
had that size) and, with `--frames N`, `FSR_LOCAL_DUMP` (a BMP of the last
window frame).

**Who is player N (16 Nov 2026).** One number means one player everywhere:
player N is machine N−1, cable port N−1, view N in the window and entry N−1
of the plan's files and controllers; player 1's GBA is the one heard. The game
takes each GBA's player number from its cable port (SIOCNT bits 4–5; port 0 is
the parent). Checked with `FourSwordsLinkProbe` on four GBAs: the lobby puts
"YOU" over P1 on machine 0, P2 on machine 1 and P3 on machine 2, and in the
game the buttons of machines 0–3 move the green, red, blue and purple Link.

Testers reported the order reversed (two players: P1↔P2; three: P1↔P3; four:
P1↔P4 and P2↔P3). The session is not reversed (above). The first runner gave
out controllers in SDL's device order: `HostWindow` took device 0 for player 1
and device N−1 went to player N. A device order that is the reverse of what
the players expect gives exactly those three reports, and SDL's order depends
on the driver, not on the pads' player lights. That is the likely cause; it is
**not confirmed** on the testers' hardware (the development machine had no
controller connected). The fix does not depend on it:

* `fsr::local_pads()` lists controllers by player light (SDL's player index:
  the XInput slot on Xbox pads), then by connection order. SDL's device order
  is not used.
* The Local page shows each player's controller by name. Holding a button
  marks that controller's row "pressed". Picking a controller another player
  has swaps the two.
* `HostWindow`'s own controller is turned off (`set_gamepad_enabled(false)`,
  local patch 0003), so no device can drive two players.
* A player keeps their device for the session. If it is unplugged the game
  pauses and the title bar names the player. A controller plugged in later
  takes a waiting place: first the one whose controller had the same player
  light, then one whose controller was the same model, then the first waiting
  place. A controller that was connected when the session started but given
  to nobody is never handed to anyone (someone else may be holding it). The
  pause key overrides the wait. `src/fs_pads.cpp`, checked with SDL virtual
  controllers by `tests/fs_pads_test.cpp` (19 Nov 2026: two of these rules
  were added after review; without them the test fails).
* The keyboard belongs to one player (player 1 by default, or nobody), on top
  of that player's controller. The left stick also works as the Control Pad.
* Files and guests are indexed by player; choosing controllers never touches
  them.

**Choices kept between runs (25 Nov 2026).** Pressing **Start** on the Local
page writes the player count, each player's controller, who has the keyboard,
the whole-number scale and the 16:9 view to `fsr_local_settings.ini`, next to
the executable. Changes left without pressing Start are not written, and the
files each player plays are not kept. `src/fs_prefs.cpp`:

* Order: a command-line flag (`--local-scale`, `--local-keyboard`,
  `--local-view`), then the file, then the default. Start writes what the page
  shows, including a value a flag put there.
* `--local` never reads or writes the file, so its scripted runs and replays
  do not depend on it. Runs with `--slot` or a scripted flag (`--frames`,
  `--no-window`, `--rom` and the like) do not either. A netplay session writes
  nothing, but one started without those flags still reads the file at startup,
  with no effect on the session.
* A missing file, a missing key or a bad value gives the default. Two players
  on one controller put all four back; a keyboard player beyond the player
  count goes back to player 1. A write that fails is only reported on stderr
  and the game starts. Deleting the file restores the defaults.
* **Limitation:** a controller is kept as its position in the list
  ("Controller N", 1–16), not as a device. If player lights or connection order
  differ on the next run (more likely without a player light, or with two pads
  of one model), a player gets another controller: check the names and the
  "pressed" marker before Start. A position with nothing connected shows "not
  connected", and that player's place waits.
* Further limits, from reading the code in review (25 Nov 2026, not run):
  * A saved position with nothing there can leave a connected controller
    unused: with player 1 on "Controller 2" and one pad connected, that pad is
    ignored for the session if no playing player has position 1, and player 1
    waits for another one. A first start with the defaults gives it to player
    1. Reassign on the page before Start.
  * Lowering the player count below the keyboard's player, or a
    `--local-keyboard` beyond it, makes the page set the keyboard to nobody
    (as it did before), and Start now keeps that. Reading the file differs: it
    goes back to player 1.
  * Started by bare name through `PATH`, the program takes the current
    directory for the file's, as the launcher does for `config.ini`.
* Checked (25 Nov 2026): `tests/fs_prefs_test.cpp`; `tests/fs_pads_test.cpp`
  (a plan read from the file, SDL virtual controllers); the executable with
  `--local guest,guest --frames 120`: a file with other values was not read
  (the session log showed the defaults) and stayed unchanged, the flags
  applied, and no file appeared when there was none; two 60-frame
  `--no-window` runs without `--local` left the file unchanged and created
  none.
* Manual checks by the maintainer (25 Nov 2026): the windowed launcher flow,
  two guests, at most one controller (Xbox 360).
  * Passed: choices kept after closing the program; changes left without Start
    not kept; the defaults with no saved choice (2 players, keyboard on player
    1, whole-number scale off, 3:2); the controller choice kept; late
    connection; detection and disconnection.
  * `--local-scale fit` over a saved `integer`: the first try was reported as
    failed; the repeat, on the same executable, passed (box unchecked, `fit`
    written after Start). The cause of the first result is unknown.
  * Connection order was reported correct, but with one controller, which
    cannot check the order among several.
* **Not checked:** several controllers (another order on the next run, two of
  one model, a saved one absent), the "pressed" marker (not reported on its
  own), a computer restart, and `--local-keyboard` and `--local-view` in the
  launcher flow. No test covers `src/main.cpp`'s use of the module (file before
  flags, saving on Start), nor that an older file survives a failed write.

**Image size and aspect ratio controls (27 Nov 2026).** The Local page's two
checkboxes are now two drop-downs: **Image size** (*Fit to available space*,
the default, or *Whole-number scale (advanced)*) and **Aspect ratio** (*3:2
(original)*, the default, or *16:9 (experimental)*). The page also says that
color and fullscreen are set in the launcher's Settings. Only the controls
changed: the same two plan fields, file keys and values, so saved choices
need no conversion, and nothing in the rendering changed.

* Checked (27 Nov 2026; Windows, `FSR_LOCAL_IRIS=OFF`): the build, and the
  `fs_prefs`, `fs_layout` and `fs_pads` tests. A scratch harness (not in the
  repository) compiled `src/fs_slots_ui.cpp`, drew it in a hidden window and
  injected mouse clicks, on test settings files: with no file the page showed
  Fit and 3:2; both entries of both drop-downs changed the plan; Start saved
  them and a new run loaded them; a change followed by Back left the file as
  it was; Start on an unchanged copy of an existing file rewrote it byte for
  byte. Two 120-frame `--local` runs of a copy of the executable, four guests
  forced to 1920×1080: `fit` with `3:2` drew 809×539 views, `integer` with
  `16:9` drew 852×480.
* Layout: the first version did not fit the screen's default 880×640 window
  with four players in 16:9 (Start and Back were cut off). Tighter spacing, a
  one-line 16:9 note and the Settings note beside the buttons made it fit, also
  at the 800×600 minimum. At 800 pixels wide the right edge of the **Keyboard**
  labels is clipped; the player rows were not changed by this work.
* Not checked: clicking through from the launcher into a game with the real
  executable (the harness repeats the save that `src/main.cpp` does on Start),
  and the page with controllers connected.

**Window layout and scaling (16 Nov 2026).** `src/fs_layout.h`, checked by
`tests/fs_layout_test.cpp`. All views have the same size and the source's
aspect (3:2), and sit together in the middle of the window:

| Views | Places |
|---|---|
| 1 | centred (layout only; there is no single-player mode here) |
| 2 | P1 left, P2 right, centred vertically |
| 3 | P1 top left, P2 top right, P3 bottom centre |
| 4 | P1 and P2 on top, P3 and P4 below |

The canvas is the window's own pixels and each GBA frame is scaled straight
into its place, so nothing rescales the picture afterwards. Nothing is
stretched or cropped; the rest of the window is black. Two scales:

* **Fit** (default): the largest size that fits. Each source pixel becomes a
  block of whole pixels (the scale rounded down) and only the leftover
  fraction is blended at block edges; inside a block no pixels are mixed. A
  whole-number scale is exact pixel repetition, and a fit within two pixels
  of one snaps to it.
* **Whole-number** (`--local-scale integer`, or **Image size** on the Local
  page): every pixel the same size, with larger bars.

On a 1920×1080 screen: two views are 960×640 each, exactly 4×, in both modes
(bars above and below are unavoidable with two 3:2 views side by side); three
or four views are 809×539 (3.37×) with Fit, or 720×480 (3×) with 240-pixel
side bars in whole-number mode. A 2-pixel gap separates the views unless it
would cost a whole-number scale.

Fullscreen is always the desktop's own mode. Exclusive fullscreen (launcher
`fullscreen = 2`) switched a 1920×1080 monitor to 1024×768 with four views
(drawn at 2.13×) and to 1440×900 with two: the mode nearest the window, which
the monitor then rescales and, at 4:3, distorts (measured with the first
runner, 16 Nov 2026).

**Diagnosis of the reported exit with four players (16 Nov 2026).** Not
reproduced, so **not fixed**:

| Run | Result |
|---|---|
| `FourSwordsLinkProbe`, 2 / 3 / 4 GBAs, 3,100 frames, cold boot to the tutorial, each GBA moving its own Link | no error; hashes `39cc9470`, `e31f15aa`, `010a73b5` |
| First runner, windowed, `--local 1,guest,guest,guest`, 3,100 frames, three times | exit code 0 |
| First runner, exclusive fullscreen (the testers' launcher setting), 4 and 2 players, 600 frames | exit code 0 (mode switch above) |
| New runner, 2 / 3 / 4 players, 3,100 frames | ended normally |

What was found: any error inside the local runner (a missing native entry,
since linked sessions have no interpreter fallback; a cable error; the window
failing to open) ended the program with one line on stderr, which nobody sees
when the game is started from the launcher. Such an error is the most likely
kind of "unexpected exit" in a part of the game no test has reached, but
which one happened is unknown. Now the runner writes, next to the executable
and overwritten by each session:

* `fsr_local_last.log`: version, players, files, controllers, window size,
  controller and save events, and on an error the frame, each GBA's mode
  bytes and the message (also shown in a dialog);
* `fsr_local_last.inputs`: every player's buttons, in `FSR_LOCAL_INPUTS` format;
* `fsr_local_last.sav`: the shared save as the session found it.

To replay a session: the same `--local` list, `--save-path` on a copy of that
`.sav`, and `FSR_LOCAL_INPUTS` on that file.

**First exit caught this way (16 Nov 2026).** A two-player game stopped in
frame 11,684 with `multiplayer native dispatch entry is missing: 08009a90
(Thumb)`. `0x08009A08` is a table of 8 Thumb pointers *inside the code area*
(`0x08009A29`…`0x08009CA1`, reached by the `bx r4` at `0x080099F8`). Its
targets are switch cases, not functions, and `tools/scan_code_pointers.ps1`
only read the data area, from `0x08138000`. The script now also looks inside
the code area: single pointers under the same rule as before (the target is a
`PUSH {…, LR}`), and tables of four or more Thumb pointers in a row with at
least three different targets, none inside the table and none on blank ROM,
which it writes as sized `[[jump_table]]`s. On this ROM that finds 22 tables,
of which this one was the only one not yet compiled, and no new single
pointer; the overlay keeps its 1,354 functions and gains that table (47,033 →
47,077 Thumb entries after regenerating). Replaying the session's inputs on a
copy of its save now runs past that frame, to frame 12,500 (where the
replay was told to stop). This is one missing entry found, not proof that
there are no others; whether it was also the four-player exit is unknown.

**Graphics reports (16 Nov 2026).** One tester saw washed-out colours and
flickering sprites compared with the original. Neither has been reproduced as
reported; what is known:

* *Colours, fact:* `game.toml` set `[video] screen = "frontlit"`, the
  engine's model of the GBA SP's front-lit panel, which lowers saturation and
  lifts black on purpose. It applies when nothing overrides it; the launcher
  passes its own Screen setting (`raw` in the test machine's `config.ini`).
  `raw` is the PPU's colours with the exact 5-to-8-bit expansion. The same
  frame through each model is visibly different (frontlit is the palest).
  The default is now `raw`, so a start without the launcher shows the same
  colours as one with it; this is not shown to be what the tester saw.
* *Colours and shimmer, fact:* exclusive fullscreen ran the picture through
  the monitor's scaler at a non-native mode and drew it at 2.13× with nearest
  sampling, which makes columns of pixels uneven, so anything that moves
  shimmers. Fixed by the layout above.
* *Flicker, fact:* the engine does not wait for the monitor's refresh
  (`GBARECOMP_VSYNC=1` opts in); the test monitor runs at 144 Hz and the game
  at 59.73 Hz. Consecutive raw PPU frames of the tutorial room show only the
  sprites' own animation, no every-other-frame flicker.
* *Not done yet:* a side-by-side with a reference (the same USA ROM in
  another emulator with colour correction and filters off, or hardware) on
  the same scene; finding out which setting the tester had, which sprites
  flickered and where. Until then the cause of that report is open. No
  saturation boost, interpolation or frame blending was added.

**Saves (decided 23 Oct 2026): merge by file.** Otherwise every GBA would own
a full copy of the cartridge's EEPROM, and whichever wrote the `.sav` last
would erase the others' progress. Instead:

1. There is still one `.sav` (section 8.1). Each GBA powers on with a copy of
   it, with the system block's current file (byte 4) set to that player's
   file. `--slot`'s boot hook then leaves byte 4 alone
   (`fsr::kBootSavedFile`), so each GBA boots its own file.
2. A file can be played by one GBA at most; the screen and `--local` refuse
   the same file twice. There are 4 files since 1 Dec 2026 (3 before; the 4th in
   its own `.sav`, section 8.1); players without one
   play as **Guest**: a first-boot save (`Image::blank()` from the player's
   ROM) with one file named `Guest2`…`Guest4`, never written to disk.
3. When a GBA's EEPROM has been written and then left alone for 60 frames
   (the game writes a file as many 8-byte blocks over several frames), and
   again on the way out, only that GBA's file is copied into the `.sav`:
   descriptors *i* (its A Link to the Past part) and 4+*i* (its Four Swords
   header), status headers and data, both mirrors
   (`fsr::save::Image::copy_file()`). The signature, the system block and the
   other files stay as they are on disk.

`tests/fs_save_test.cpp` covers `copy_file()` (one file merged, the others
untouched) and `set_current_file()` (byte 4 in both mirrors, checksum valid
through a reload).

**Checked:**

* `--local 2,guest` with `tests/m3_two_gba.inputs`: both GBAs link and
  enter the game together, side by side, at full speed (2,800 frames in
  47.6 s, about 59 fps).
* Four players (`--local 2,guest,guest,guest`) and three
  (`--local guest,2,guest`) with the same inputs on every GBA: everyone enters
  the same game, each screen following its own Link.
* `FourSwordsLinkProbe` gives the same final hash as in section 9.

**Finding: 3–4 GBAs needed the same handshake time.** With the reference
times (8,376 cycles for three GBAs, 10,486 for four) every GBA waits forever on
"Linking with other systems…", exactly as two did in section 9. With 5,243
cycles they link and play. On a real cable four GBAs take longer than two, so
this points at our timing on the parent's path (the recompiled CPU reaching
`0x0800C576` too early) rather than at the cable. `src/fs_boot.cpp` now sets
5,243 for 2, 3 and 4 GBAs. The root cause is still open (section 9).

**Checks for the first playtest build (19 Nov 2026,** `playtest-rc1`**,**
docs/PLAYTEST.md**).** Without people:

* Unit tests: `fs_save`, `fs_layout` and `fs_pads` (controller assignment
  with SDL virtual controllers) pass.
* `FourSwordsLinkProbe` with `tests/inputs/` (from
  `tools/make_local_inputs.py`): identity scripts for 2, 3 and 4 GBAs, and
  24,000-frame soak runs with a different random walk per player. The soak
  runs stay on the tutorial's first floor and cover it from its bottom to
  its top edge; each GBA's camera follows its own Link. Four-GBA soak runs
  of 24,000 frames in each of the four other stages, with floor exits forced
  through `0x03005050`, cover their three floors, a game over and the return
  to stage select. No missing native entry. One stop
  (`02016d90 (ARM)`) came from the test device: the forced exit landed on
  the stage-select screen; without it the same run completes.
* The user's recorded two-player session that stopped in frame 11,684
  (`0x08009A08`, above) runs past that frame on this build.
* Quitting: in the linked lobby, B pressed twice by any player reaches lobby
  step 7 and the quit hook; the session returns to the launcher.
* Saving: no automated run made the game write its EEPROM, not even past a
  boss and the fairy fountain. The merge of real game writes into the `.sav`
  is still unseen; the playtest checks it (PLAYTEST §3 F).
* Performance of the real executable on the development machine:
  6,000 frames of the soak scripts at 1920×1080 (budget 16.74 ms a frame):

  | Players | View | Work per frame | Emulation | Frames over budget | Stalls |
  |---|---|---|---|---|---|
  | 2 | 3:2 | 6.79 ms | 5.08 ms | 11 | 0 |
  | 2 | 16:9 | 8.61 ms | 6.88 ms | 11 | 0 |
  | 3 | 3:2 | 10.06 ms | 8.19 ms | 17 | 0 |
  | 3 | 16:9 | 12.78 ms | 10.85 ms | 25 | 0 |
  | 4 | 3:2 | 13.91 ms | 11.88 ms | 683 | 0 |
  | 4 | 16:9 | 17.89 ms | 15.68 ms | 3,859 | 201 |

  Drawing takes under 1 ms and presenting about 1.3 ms; emulation is the
  rest, one GBA after another on one thread. Four players in 16:9 do not
  keep full speed on this machine (about 93 %); four in 3:2 do, with
  frames now and then shown late. Four players should use 3:2 (the Local
  page warns).

* **Four players, first optimization (26 Nov 2026).** Measured on the real
  executable: 7,800 frames of a fixed four-guest script, 1920×1080
  borderless, muted, vsync off, same machine, executable run from the system
  drive. Emulating the four GBAs on one thread was 88–90 % of the work, and
  16:9 lost its time composing the 284-column pictures (6.9 of 21.4 ms of a
  sampled stage-play frame). Patch 0005 stops initializing two 1,280-entry
  arrays on every scanline. Previous and new executable, alternated, mean work
  per frame of three passes each:

  | Frames | Segment | 3:2 before → after | 16:9 before → after |
  |---|---|---|---|
  | 601–2400 | lobby and stage start | 11.21 → 11.30 ms | 14.60 → 13.66 ms |
  | 2401–5400 | stage play | 15.62 → 15.65 ms | 20.20 → 19.07 ms |
  | 5401–6600 | item menu open | 15.19 → 15.26 ms | 19.99 → 19.06 ms |
  | 6601–7200 | stage play, 600 frames | 15.69 → 15.64 ms | 20.21 → 19.58 ms |

  Frames 7,201–7,800 have no block in the session log and are not in the table.
  Four players in 16:9 still miss full speed: 2,992 of 3,000 stage-play frames
  over 16.74 ms (3,000 before), about 2.3 ms short on average (roughly 88 % of
  full speed, estimated from the work time). The last stretch saved less (pairs
  1.14, 0.39 and 0.36 ms) than stage play (1.22, 1.12, 1.05). Same stalls (one
  per run, at start-up). Single worst frames were close to the previous
  executable's except isolated ones, the largest 31.6 ms against 24.8 ms in the
  16:9 lobby in one of three passes. Percentiles were not measured that day (see
  the next entry). Output checked as unchanged: the old and new compositor on
  20,000 random states; session state, the four views and the window on all
  7,800 frames in 3:2 and 16:9 with the unpublished iris prototype off and on;
  and window captures at five frames. The table above this entry uses another
  script and is not comparable. Evidence is local only (`local/perf/`, not
  committed).

  **What was built.** Every measurement and in-game check of this optimization
  (this entry and the next) comes from a working tree that also carried
  unpublished work: a local engine patch numbered 0004 and changes to the 16:9
  view for an area-entry iris prototype, switched off unless said. The times in
  these entries are those of that tree.

  **Validation of the committed stack (27 Nov 2026).** The tree as committed
  (engine patches 0001–0003 and 0005, none of that work) was exported to a
  separate folder, its engine prepared with the README's commands, and built
  there: CMake stops while 0005 is missing; the game and the link probe build;
  `fs_save`, `fs_layout`, `fs_prefs` and `fs_pads` pass. 6,052 built compositor
  scenes and 20,000 random states give identical output before and after 0005
  (both programs without the one hook that only 0004 declares). Windowless
  replays (16:9 7,800 frames, 3:2 3,000) match, frame by frame, the session
  state, views and window picture of the replays of 0005 on the mixed tree. The
  generated C++ and the BIOS output were copied, not regenerated. A fresh build
  with the default parallelism ran out of memory on the development machine (32
  GB of RAM); it completed with `--parallel 6`. Nothing was timed, no window or
  launcher was opened and the probe was not run. Evidence is local only
  (`local/commit-prep/`, not committed).

* **Patch 0005: p99, peaks and stalls (27 Nov 2026).** Two instrumented
  executables (per-frame parts kept in memory) that differ only in the
  compositor object, same script and conditions, five passes per view and
  executable, alternated. Criterion fixed beforehand: worse if the mean over
  passes of a segment's p99 or maximum rises by more than the larger of the
  old passes' range and 0.4 ms, or if a new pass has more stalls (> 35 ms)
  than the worst old one. Nothing was worse in either view. p99 of the work
  per frame, old → new:

  | Frames | 3:2 | 16:9 |
  |---|---|---|
  | 601–2400 | 16.80 → 16.82 ms | 21.25 → 20.39 ms |
  | 2401–5400 | 18.11 → 18.30 ms | 23.21 → 22.17 ms |
  | 5401–6600 | 17.29 → 17.39 ms | 22.57 → 21.52 ms |
  | 6601–7799 | 18.05 → 18.42 ms | 23.22 → 22.19 ms |

  In 16:9 the compositor took 0.93–1.00 ms less per frame in all four
  segments, every new pass below every old one; mean work fell 0.67 (menu) to
  1.01 ms (stage play 2401–5400). In 3:2 these builds showed mean work 0.15 to
  0.29 ms higher with the new object, outside the compositor. The modified
  function does not run in 3:2 (from the code), and the pair of normal
  executables of 26 Nov showed −0.09 to +0.04 ms; code placement or run
  variation are candidates, neither shown. The maximum comparison is weak:
  isolated slow frames in both builds widened its margins up to 12.6 ms. The
  largest new ones (34.0 and 27.3 ms) occurred in one pass of five, with
  emulation outside the compositor slowing too; they are not shown to come
  from the change. Stalls: one in an old pass, none in new ones. The 31.6 ms
  lobby frame of 26 Nov did not recur. Frame 7,800 is not recorded; Parsec and
  recording not measured.

* **Four players, second optimization (patch 0006, 27 Nov 2026).** After 0005
  the regular-background loop was still most of composing the wide picture
  (about 3.9 of 5.5 ms in 16:9 stage play, estimated from the 26 Nov samples).
  In the 240 native columns of a background with no coordinate provider (here
  every one but the HUD layer, BG0) it repeated the map lookup and tile read
  for every pixel, and 59 % of the native tile rows of the four layers were
  empty in stage play. 0006 reads the map entry and the tile row once per run
  of up to eight columns and skips an empty row. Margins, provider layers, the
  high-resolution path and the 3:2 renderer keep the old code; from the code
  and the call logs below, providers are called as before.

  The usual executables with 0005 and with 0006 (that prototype off), same
  script and conditions as the first optimization, 16:9 only, three passes each,
  alternated. Criterion fixed beforehand: at least 0.8 ms less mean work in
  stage play and in the menu, with every new pass below every old one. Met.

  | Frames | Segment | Work per frame, 0005 → 0006 | Frames over 16.74 ms | Worst frame of each pass, 0005 | 0006 |
  |---|---|---|---|---|---|
  | 601–2400 | lobby and stage start | 13.97 → 12.83 ms | 189 → 124 | 23.4, 23.3, 23.5 | 23.3, 23.8, 23.4 |
  | 2401–5400 | stage play | 19.79 → 18.12 ms | 2,998 → 2,727 | 26.5, 26.0, 26.2 | 22.6, 25.8, 30.4 |
  | 5401–6600 | item menu open | 19.71 → 17.71 ms | 1,200 → 1,083 | 23.3, 23.0, 28.8 | 20.6, 21.1, 21.7 |
  | 6601–7200 | stage play, 600 frames | 19.85 → 18.25 ms | 600 → 551 | 24.4, 24.6, 26.3 | 21.7, 21.9, 27.8 |

  Four players in 16:9 still miss full speed: about 1.4 ms short in stage play
  and 1.0 ms in the menu. Stalls: one per pass in frames 1–600, in all six
  passes, none elsewhere; the only frame over 33.5 ms in each pass is frame 6
  (worst of frames 1–600: 50.4, 44.7, 46.2 ms with 0005; 45.4, 42.8, 54.3 with
  0006). No segment is worse by the maximum or stall rule of the 0005
  comparison, but one new pass each reached 30.4 and 27.8 ms in stage play,
  above any old pass there; not explained. **p99 was not measured.** The same
  0005 executable took 19.07 ms in stage play and 19.06 in the menu on 26 Nov
  and 19.79 and 19.71 here (cause not studied): compare passes of one session
  only. The saving is larger than the one of the compositor timed alone (stage
  play 1.46 ms, menu 1.63; one pass without a window, warm caches); why is not
  shown.

  Output checked as unchanged against 0005: 6,052 built scenes (16 and 256
  colours, flips, windows, blending, scroll inside a tile, both ends of the
  native region, the end of VRAM, transparent rows, coordinate providers), with
  identical pictures and provider call sequences, and an independent model of
  the native columns in the scenes without blending or an OBJ window; 17 faults
  planted in the new code, all detected; 20,000 random states; replays without
  a window with identical session state, four views and window picture (16:9
  7,800 frames; that prototype on, and 3:2, 3,000 frames each), where the
  windowless 0005 replay also matched the state and the views, not the window
  picture, of the fullscreen passes of 26 Nov; and three fullscreen captures of
  the 1920×1080 frame the game hands to the window (frames 2,300, 3,000 and
  6,300; what reaches the monitor is not captured). Not covered: the
  high-resolution path, a foreign background, bosses and other stages in game,
  3:2 timing, Parsec and recording. A read-only independent review before
  building found no defect in the new path; the weaknesses it found in the test
  tools were fixed and not reviewed again, and running the tests showed one more
  (window scenes repeating the same register values), also fixed. Evidence is
  local only (`local/perf/opt2/`, not committed).

  **Accepted** by the maintainer on 27 Nov 2026, under the criteria agreed
  beforehand and within the conditions tested above. The acceptance does not
  close four-player performance (16:9 is still short of full speed) and does
  not verify that p99 has no regression (not measured); the isolated peaks stay
  unattributed and the coverage listed as not covered stays pending.

  **What was built.** Like 0005, 0006 was measured and first checked on a tree
  with that unpublished work (engine patch 0004 included). Its patch file keeps
  one line of context instead of three so that it applies without 0004, with the
  same added lines.

  **Validation of the committed stack (27 Nov 2026).** The tree as committed
  (0001–0003, 0005, 0006) was brought into the same separate folder and built
  incrementally: CMake stops while 0006 is missing; the game and the link probe
  build and the four `fs_` tests pass. The 6,052 scenes and the 20,000 random
  states are identical before 0005, with 0005 and with 0006, and the windowless
  replays of 0006 (16:9 and 3:2, same lengths) are identical to those of the
  committed 0005 and of 0006 on the mixed tree. The planted faults were not
  repeated and nothing was timed: the times above are the mixed tree's.

* Each local session now also keeps `sessions/YYYY-MM-DD_HH-MM-SS/` next to
  the executable (`session.log`, `inputs.inputs`, `start.sav`, `config.ini`,
  `keybinds.ini`), never overwritten. The log starts with the build's commit
  and engine patches, writes every GBA's mode, stage state, stage, floor and
  camera every 600 frames, and the work time per frame.

**Smoothness after the first manual test (24 Nov 2026).** The session
(two players, 16:9, 53,125 frames, 33 stalls, peaks up to 368 ms) was
replayed exactly from its `inputs.inputs` and `start.sav`. Each run's log
now lists every frame over 33.5 ms with each part and the page faults it
caused, and the time between presents. Two causes, both shared by 3:2 and
16:9:

* *Frame pacing.* The local runner waited with `sleep_until`, which on
  Windows wakes on the ~15.6 ms system tick: 16.74 ± 4.5 ms between presents,
  only 61 % of frames between 15 and 18.5 ms, the same with
  `GBARECOMP_VSYNC=1`. It now uses the engine's `FramePacer`, as single
  player does: 16.78 ± 0.75 ms, 99.4 % between 15 and 18.5 ms, in 3:2,
  16:9 and with vsync. The game runs at 59.6 fps instead of 59.73 (a late
  frame is never paid back with a short one).
* *Code read from disk on first use.* The project is on a 5,400 rpm hard
  disk and the executable is about 111 MB of code. Run from a copy made with
  unbuffered I/O (so nothing of it is cached), 84 frames took over 33.5 ms,
  up to 694 ms, all in "emulation", each with 160–300 page faults: the
  intro, area changes, first encounters. `main()` now asks Windows to read
  the whole image in the background at startup
  (`PrefetchVirtualMemory`): the same cold run has 1 slow frame (the first),
  worst 42 ms.

**The session log (24 Nov 2026, second manual test).** A three-player
16:9 session over Parsec stalled once every 600 frames: the scene line the
log writes then took 20-140 ms in "logging" (the line was flushed with
`std::endl` on the frame loop's thread, to two files on the 5,400 rpm disk,
while OBS was recording to the same disk). The log and the input record are
now queued and written by a thread of their own. Replaying that session's
first 12,000 frames (3 players, 16:9, same inputs, no Parsec), alternating
old and new executables: "logging" at most 20.6 and 22.7 ms before, 0.0
after; stalls (present gaps of 35 ms or more) 19 and 28 before, 3 and 1
after. The inputs file it writes is byte for byte the session's own.

The same whole session replayed without Parsec or OBS (old executable):
13.66 ms of work per frame on average (emulation 11.63), 596 of 66,616
frames over 16.74 ms and 105 stalls, about one per 600 frames (the log
line). The session
itself, with Parsec and OBS on the same PC: 15.46 ms (emulation 12.73),
17,128 over and 112 stalls. So three GBAs in 16:9 fit in a frame on this PC,
with about 2-3 ms to spare in a stage; the two programs together cost about
1.8 ms per frame and pushed a quarter of the frames late. Which of them
costs what was not measured apart.

Not explained: one 150 ms frame in one warm run, with no part of it
measured as slow; it did not happen again. Link's shadow, reported as
flickering, is the game's own: its sprite (16×8, tile 769) is in OAM only
on every other frame, a usual GBA way to make a shadow look see-through on
a slow LCD. It is kept. On a 144 Hz monitor each GBA frame stays on screen
for 2 or 3 refreshes, unevenly, which may make that 30 Hz blink more
visible than on the GBA; that is presentation, untested on other refresh
rates.

**Still open:**

* No 2,800-frame run writes the EEPROM, so only the unit tests check the
  merge. It still needs a real check: finish a stage in a local game and
  confirm that the file's medals and progress reach the `.sav`.
* The windowed flow (launcher → files → Multiplayer → Local) is built and its
  parts were run, but nobody has clicked through it yet, and the new
  controller choices have not been tried with real controllers (order,
  "pressed" marker, unplugging and plugging back). Update (25 Nov 2026): the
  maintainer clicked through it with two guests and one controller; what passed
  and what is still untried is listed above.
* A real game with four people, and anything past the tutorial with two or
  three.
* Online play (`multiplayer_runner.cpp` upstream) never writes a player's
  `.sav`, only paired checkpoints, so progress made online is lost. The fix is
  the same as here, in the engine (an upstream PR).
* The Local page's choices are kept between runs (above), controllers by
  position only; with real controllers it has been tried with one at most.
* Controller buttons are fixed (SDL's standard layout); only the keyboard
  follows `keybinds.ini`.

## 11. Real widescreen 🔬 (findings, 16 Nov 2026)

Goal: a 16:9 view that shows more of the world, with the 3:2 picture kept as
an option. Not a stretched, cropped or letterboxed picture. **Experimental**:
local multiplayer has it as an option (`--local-view 16:9`, or **Aspect
ratio** on the Local page), checked in the tutorial and on the three floors of
the four other stages, boss rooms included; 3:2 stays the default.

**What the engine gives.** The PPU can render extra columns
(`set_view_margins`), games supply what goes in them through providers
(`g_ws_tilemap_provider`, BG and OBJ placement hooks, `g_ws_pillarbox`), and
`GbaNetplayPresentation` is a host-only mirror PPU per machine: the real PPU
stays at 240×160 and the mirror never enters a snapshot or a state hash.
`game.toml`'s `widescreen = 0` turns none of this on by itself.

**Prototype.** `FourSwordsLinkProbe --wide 284` gives every machine a mirror
284 columns wide with no provider and saves both pictures. Results on the
four-GBA tutorial run:

* The session hash is the same with and without the mirrors (`010a73b5`): a
  wider presentation does not reach game logic, collisions or the link.
* In the game BG0–BG3 are all 256×256 text maps (`BGxCNT` = `1F0C`, `1D05`,
  `1C02`, `1E07`). The hardware holds 16 pixels beyond the 240 on screen; 284
  needs 44. The margins show the far edge of the map wrapped around, not the
  room.
* The hearts, rupee counter and item icon keep their 240-wide coordinates, so
  they sit inside the picture instead of at its edges.
* The camera stops at the room's edge as computed for 240 pixels.

**What a real adaptation needs,** in order:

1. The room's tile map in RAM (the hardware maps are only a scrolling window
   onto it) and a tilemap provider that reads it for the margin columns.
   *The Minish Cap* names (`zeldaret/tmc`) are the reference; addresses and
   names only.
2. The HUD moved to the wide picture's edges through the OBJ/BG placement
   hooks, on the mirror only.
3. A rule for rooms narrower than the view and for the camera's edge stops:
   show what exists, bars for the rest.
4. Sprites near the edges. The game decides which objects exist from its own
   240-wide view; objects may pop in inside the margins. Showing them earlier
   means changing game logic, which must not happen: every GBA of a session
   has to compute the same thing.
5. Title, lobby, menus, stage intro and cut-scenes stay 3:2 with bars
   (`g_ws_pillarbox`), and are listed here when known.

**First working version (16 Nov 2026).** `src/fs_wide.cpp` is the game's
view policy; `src/fs_local.cpp` gives each GBA a mirror 284 columns wide when
16:9 is chosen, and `FourSwordsLinkProbe --wide 284 --room 1` does the same
without a window. What it reads, all found by matching the hardware tile maps
against RAM (`--dump 1` writes the memory of every GBA at each `--shots`
frame):

| Address | What |
|---|---|
| `0x03000470`, `0x03000472` (u16) | Camera X and Y: the world pixel at the screen's top-left. BG1 and BG2 scroll by their low 9 bits |
| `0x03000478`, `0x0300047A` (u16) | Stage width and height in pixels (1008×1008 in the tutorial) |
| `0x020031D0` | BG1 (upper layer) tile entries for the whole stage: 128×128 hardware entries, `0x100` bytes per row |
| `0x02016D90` | The same for BG2 (lower layer) |

In the tutorial, with four GBAs, the visible 30×20 tiles of both layers match
those buffers entry for entry (600 of 600) in every capture, and the whole
stage can be drawn from them.

* Step 1 ✅: margin columns of BG1 and BG2 come from those buffers, inside the
  stage's size. BG0 (the HUD and text) and BG3 draw nothing in the margins.
* Step 3 ✅ (horizontal): where the camera stops at the stage's edge, the 240
  native columns slide toward that side of the picture instead of leaving an
  empty margin. The slide follows the BG2 scroll register, which is what the
  frame is drawn with; the camera variable runs one frame ahead of it while
  the camera moves. Checked at a stage's left edge: the native picture sits at
  column 0, at column 1 with the camera at X = 1, and at column 22 in the
  open, identical pixel for pixel to the 240-wide frame.
* Vertical edges: the view is no taller than the original, so the camera's
  own stop at the top and bottom already keeps every row inside the stage,
  and the margin columns use the same rows. Nothing was changed for them.
  This follows from the code; the recorded session never reaches a top or
  bottom edge (camera Y stays between 84 and 748 of 0–848).
* Step 5 ✅ as far as the recorded session goes. Outside game mode 2 (title,
  lobby, file and menu screens) the margins are black. Inside mode 2 the byte
  at `0x03005050` is the stage's own state: 8 entering an area, 9 play, 10
  leaving an area, 1–7 loading the next one, 11 a fallen player
  (`FourSwordsLinkProbe --map-log F` writes it per frame with the camera and
  how many on-screen tiles differ from the buffers):
  * Play: the screen always shows what the buffers hold. At most 44 of a
    layer's ~600 tiles differ, for one frame, when the game changes part of
    the map.
  * Leaving an area: the fade is a blend, and the margins fade with it.
  * Loading (91 frames): the screen is black and matches nothing. The margins
    are drawn only while no more than 150 tiles of either layer differ, so
    here, and on any screen that uses BG1 and BG2 for something else, the
    picture is 3:2 with black bars.
  * Entering an area: the game opens the picture with a window that grows.
    A margin row appears once the window covers that whole row of the native
    picture, so the margins open a little after the centre does. They never
    show the room ahead of the effect.
  * A fallen player, text boxes: as in play; the HUD keeps its 240-wide
    placement while a text box is open (step 2).
* Step 2 ✅: the HUD is BG0, unscrolled: the counter at the top left, the
  hearts at the top centre, the item frame at the top right and the rupees at
  the bottom right, plus one priority-0 sprite, the item icon. The left group
  is drawn at the picture's left edge, the right group at its right edge and
  the hearts stay in the middle; a priority-0 sprite whose centre is on a HUD
  tile moves with that tile. This happens only while BG0 holds the HUD and
  nothing else (no window enabled, BG0 unscrolled, tiles only in the HUD's
  places, no group across a cut). Otherwise, for example while a text box is
  open, the HUD is drawn where the 240-wide screen puts it, so the box is
  never cut; the HUD therefore steps 22 pixels inward while a box is open.
  Seen on both floors of the tutorial, with and without text boxes.
* Step 4 ✅ for the 284-column view: the game does not cut sprites off at the
  screen's edge. Over a recorded two-player session (12,500 frames, 620,000
  world sprites; `FourSwordsLinkProbe --oam-log F` writes the camera and every
  sprite per frame) it draws every object whose left edge is between about
  −80 and 303; no sprite has a 9-bit X between 304 and 415. The view shows
  columns −22 to 261, so everything it can show is already in OAM. One thing
  was wrong: OAM X has 9 bits, so an object at 256–303 is read by hardware as
  −256…−209 and was missing from the last 6 columns of the right margin (up
  to 28 when the picture slides at a stage's edge) until it came below 256.
  The view now reads X values 256–359 as positive. Checked by drawing the
  same recorded frames with and without the rule: the only pixels that change
  are those sprites, in the last columns, and the session hash is the same.
  Left open: a sprite 64 pixels wide can still appear late on the left when
  the picture has slid fully (it would need X below −80), and whether the
  game creates or removes objects by distance inside this range is not known.
* The session hash of the four-GBA probe run is the same in 3:2 and in 16:9
  (`010a73b5`).

**The other stages (16 Nov 2026).** The recorded session only covers the
tutorial, "Chambers of Insight", and its second floor (an earlier note here
called that floor "the stage after the tutorial"; it is not). A new file
cannot pick anything else, so the other stages were reached by writing to RAM
from the probe. How a stage is chosen:

| Address | What |
|---|---|
| mode 5 | "CHOOSE A STAGE", between the lobby and the stage. With a new file the cursor only has Chambers of Insight |
| `0x03006C81` (u8) | The stage chosen on that screen, 0–3 |
| `0x03006C82` (u8) | Non-zero: the tutorial is played whatever was chosen. `0x08012C5E` stores 4 in the stage byte when this is set, else the chosen stage |
| `0x03006C84` (u8) | Floor, from 0 |
| `0x03006C87` (u8) | The stage being played: 0 a cave with water, 1 lava, 2 a palace in the sky, 3 forest, 4 Chambers of Insight (named here by what they look like) |
| `0x03000420` block | Rebuilt for each floor by `0x0802C89C`: `+9` the floor's tile set, `+0xB` the floor number shown on the HUD |

`FourSwordsLinkProbe --poke F:ADDR:BYTE,...` writes a byte to every GBA's RAM
before frame F. Holding `0x03006C82` at 0 and `0x03006C81` at 0–3 from frame
1,945 to 2,110 (the map screen and the confirmation) loads each of the four
stages on two GBAs. This is a test device only: it skips the game's own rule
that the tutorial comes first, and nothing in the game does it.

In each of the four, with both players walked around for 2,650 frames:

* the tiles on screen match the buffers on every frame, on both GBAs (no
  frame with a single differing tile), so every stage keeps its map in the
  same two buffers; all four are 1008×1008;
* the native picture inside the wide one is identical to the 240-wide frame;
* the stage edges that the recording never reached are on screen: the bottom
  edge (camera Y = 848, cave), the left edge (camera X = 0, palace: native
  picture at column 0) and the right edge (camera X = 768, forest: native
  picture at column 44, no empty column);
* the HUD is at the picture's edges.

**Later floors and bosses (16 Nov 2026).** Writing 10 (leaving an area) to the
stage's state byte `0x03005050` during play makes the game leave the floor
and load the next one by its own path, as it does when the players reach the
exit: the floor byte goes up and the next floor is generated and loaded. Done
at frames 2,600, 3,500 and 4,400 in each of the four stages (again a test
device: the floor is not played). Each stage has three floors, the third with
its boss; `FourSwordsLinkProbe --map-log` now also writes the stage and the
floor.

* On floors 2 and 3 of every stage, in play, the on-screen tiles match the
  buffers on every frame, and the native picture inside the wide one is
  identical to the 240-wide frame at every capture.
* Boss rooms: the forest boss and the palace's boss room, with its text box
  and with the HUD hidden during the scene, draw their real room in the
  margins. No boss was fought: the captures are of the first seconds in the
  room.
* A top edge is on screen on the second floor of the cave and of the forest
  (camera Y = 24, X = 0: native picture at column 0).
* Loading a floor: the screen is black and the margins with it, as between
  the tutorial's floors.
* After the forest's boss floor the game enters mode 4, a fairy fountain. Its
  room is exactly one screen wide (camera X = 32, nothing but a plain fill
  beyond), so there is nothing real to show at the sides: it stays 3:2 with
  black bars, like every mode other than 2. Trying it wide gave two flat
  green bands with the trees cut at the old edge, so it was left as it was.
* Forcing the exit a third time, on the boss floor, only moved on in the
  forest; in the other three the game stays in the leaving state.

Not checked: a boss fight itself and whatever a boss does to the picture
(shakes, flashes, large or rotating sprites), a stage finished by playing it,
the start of a stage as the game shows it without the forced choice, a HUD
with more hearts or a longer rupee count than a new file has, play with
people, and speed on a slower machine.

The window layout takes the view size: four 284×160 views fill a 1920×1080
screen (957×539 each).

**Speed (19 Nov 2026).** In 16:9 each GBA was drawn twice: by its own PPU at
240 columns and by the mirror at 284. The GBA's own PPU now keeps its timing
and registers but stops drawing (`set_rasterization_enabled(false)`, as in
online play); the memory of four GBAs is byte-identical with and without it.
What remains is the engine's wide compositor: four GBAs take 12.0 ms a frame
with a 240-column mirror and 15.2 ms with a 284-column one (probe, no window;
the game's providers add 0.6 ms). Four players in 16:9 therefore run at
about 93 % speed on the development machine, and the Local page warns;
two and three players keep full speed (table in section 10).

**After the first manual test (24 Nov 2026).** A 53,125-frame two-player
session in 16:9, replayed exactly from its `inputs.inputs` (all 88 scene
checkpoints match), showed two defects of the wide view, both fixed:

* *The HUD jumped.* The rule above was all or nothing: any BG0 tile outside
  the HUD's places put the whole HUD back at its 240-wide place. That
  happened in 38 % of play frames: every "+20" rupee popup (two seconds,
  just above the counter), every message ("You lose 50 Rupees!", "A Rupee
  Wraith appeared!") and the whole boss floor, whose rupee counter
  ("x2 2132") starts one column further left. Now every BG0 cell is placed
  on its own, every frame: in the top four rows a group starting at the left
  goes to the left edge, the hearts stay in the middle, the group at the
  right goes to the right edge; in the bottom five rows the group reaching
  the right side (counter, popups) goes to the right edge; everything else
  (messages, menus) stays with the 240 native columns, lined up with the
  world and its sprites. A group is a run of used cells with at most one
  empty cell inside.
* *Black blocks beside the menu.* The pause menu (held L) is drawn inside
  WIN1 (x 80–160, y 40–120), WINOUT showing the world. The engine draws a
  margin row black when the window is not uniform along it. While windows
  are on and WINOUT shows BG1 and BG2, the margins are now treated as
  outside every window (`g_ws_authored_margin_layers`), so WINOUT decides
  there, as beside the menu on the GBA. The area-entry effect has WINOUT = 0
  and keeps black margins.

Checked from saved states of the session: the menu opened at the stage's
right edge, at its left edge and while walking (the menu does not pause the
game), messages, the boss floor and the area-entry effect. The four-GBA
session hash is unchanged (`2cc03dd9`). Not seen: the "P1 is down!" message
(not in the recording).

The same session also showed stutter in both views. That was not the wide
view: frame pacing and code read from disk on first use (section 10).

**Bands (24 Nov 2026).** Screens shown 3:2 inside the 16:9 view (title,
lobby, stage select, fairy fountain, loads) had black bands, which read as
part of the picture and made the change of shape abrupt. The window now
fills those bands with a fixed dark grey (RGB 34, 34, 38; `kWideBandColour`
in `src/fs_wide.h`), so each view keeps its 16:9 shape. Only the bands are
filled: `fsr::wide_bands()` is true when the wide view itself decided the
frame is not a stage; black that comes from the game (the area-entry
effect's WINOUT = 0) stays black. Checked in the executable at the lobby,
stage select, area entry and play.

**The rupee counter beside a hint (24 Nov 2026, second manual test).** The
three-player session of 24 Nov (66,617 frames) was replayed in
`FourSwordsLinkProbe` and every frame's HUD placement logged (`--map-log`
with `--wide` now ends with `fsr::wide_hud_groups()`: each run of BG0 cells
and where it went, taken from the map the frame was drawn with). Only one
group ever changed place during play: the rupee counter. The one-line hints
of the forest stage ("Pull them both to reveal the ...", a three-row box at
columns 0-21) end one cell before the counter (columns 23-28), the one-cell
gap joined them, and the counter went to the native columns with the box,
22 columns inside the picture, for about 5 s at each of 12 hints (3,789
frames per player). A run that is not a HUD group as a whole is now split at
a gap when the piece at its end is one on its own; the box stays with the
picture and the counter at the edge. After the fix the whole session has no
HUD group changing place while it stays on screen, except two frames on
player 2 where a large box opening and closing touches the "+20" popup
without a gap (13,700 and 58,614). Evidence image:
`build/diag/playtest-fixes/hud-hint-before-after.png` (3:2, 16:9 before,
16:9 after, frame 52,410).

**The area-entry iris in 16:9 (24 Nov 2026).** The triangle iris (WIN0
rewritten every scanline, WINOUT = 0, frames 2,040-2,123 of that session) is
drawn exactly as in 3:2 inside the native 240 columns. In the margins, the
engine continues a scanline only when all of its 240 pixels have the same
window control (`gba_ppu.cpp`, the rule for providers without authored
margins), so while the triangle is wider than the screen the margins open
row by row in rectangles instead of following its edges, for about the last
30 frames. Alternatives, not chosen yet: keep the margins black for the whole
iris; extrapolate each scanline's window edges into the margins (an engine
change); or keep the current rows.

**The iris prototype is not part of this version.** An experiment that continued the
iris into the margins (26 Nov 2026) exists only in the maintainer's working tree: it needs
an unpublished engine patch (0004) and a module that restates a routine of the game, so
neither is committed. Its notes, measurements and limitations are not in this document;
this version opens the margins row by row as described above. Where a check below says
`FSR_LOCAL_IRIS=OFF`, it refers to that local build option, which this version does not have.
The timings that mention the prototype were taken with it present.

*Build without netplay* (`-DGBARECOMP_NETPLAY=OFF`, 26 Nov 2026, with the local iris
module off). It does **not** build as it is: one line of `src/main.cpp` uses the netplay
launch type (compiling that file from `2d400d3` fails the same way), and
`FourSwordsLinkProbe` does not link (it uses the wide view unconditionally, as it
does in `2d400d3`; that commit's probe was read, not linked). With that line guarded in a scratch
copy, everything else of the game compiled and linked, its five `fs_` tests
passed, and a two-player run fell back to 3:2 as intended. Not fixed here.

## 12. Launcher redesign "Sala", phase 1 (28 Nov 2026)

Visual reference: the maintainer's mock-up (`local/design-review/Sala.png`, not
in the repository): top navigation, large cards, flat colours and a visible
lavender focus.

This text describes the pages with every way to play offered; what the local
multiplayer beta closes is listed at the end of the section.

**One window.** Home (**Single player**, called **Play** before the beta;
**Local play**; **Netplay**), **Settings**, the
file screen and the Local page are drawn in the recomp-ui launcher's own window,
which can be resized down to 800×600. The header leads to Play, Settings,
Controls, Game files and Mods.

* **Single player** shows the three cartridge files (section 8.1) and starts the chosen
  one with the launcher's own PLAY checks (BIOS prompt, ROM patch, mods).
  **Local play** opens the Local page (section 10) as a dialog over Home and has
  the focus when the launcher opens in the beta.
  **Netplay** opens the launcher's stock netplay pages, which keep their own
  header. Without a usable ROM and BIOS, Play and Local play go to Game files.
* **Settings** holds Display mode, Window scale, Screen model (*Direct colors
  (Raw)* for `raw`), Linear filtering and a link to Local play; below them
  Volume, and under *Launcher* the theme, the language and *Skip the launcher on
  start*. The game settings are the same `config.ini` values as before, saved as
  before: when a game starts. Exclusive fullscreen is **not** converted; the row
  says that local play opens it borderless.
* **Controls**, **Game files** (ROM, save, BIOS) and **Mods** show the stock
  panels.
* **Theme** (dark, light) and **language** (English, Spanish) apply at once and
  are kept in `fsr_launcher_ui.ini` next to the executable (`src/fs_ui_prefs.*`).
  Spanish covers the header, Home, Settings, the files, the Local page and their
  dialogs. Controls, Mods, Netplay, the contents of the Game files panels, the
  stock launcher's dialogs and save error messages stay in English.
  The header tab is still called Play.
* With the launcher skipped, the file screen still opens in its own window as
  before, in its old dark colours (the saved language applies). With `--slot`,
  Single player starts that file and Local play is disabled.

**How it is built.** `patches/recomp-ui/0001-launcher-host-ui.patch` adds
optional host hooks (theme, fonts, style, header, body, footer) and exposes the
PLAY button's action; a host that registers nothing keeps the stock launcher.
The pages are `src/fs_sala.cpp`; `src/main.cpp` takes the player's pick from
them instead of opening the file screen.

**Keyboard and pad.** Dear ImGui's directional navigation weighs only one level
of flattened child windows while the launcher's window has a candidate of its
own: a page in a nested child was skipped for the footer's Back. So the pages
are drawn straight into the launcher's body, the footer is a window of its own,
and on these pages the stock panels are flattened. Escape or the pad's B goes
back one step; a list or dialog takes that press first and returns the focus to
the control it came from. The Erase dialog now starts on **Cancel**.

**Checked (28 Nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`)**, running a copy of the
executable on copies of the settings and the save, in a hidden launcher window
driven by `LNG_SCRIPT` (injected mouse and keyboard events, and a **virtual**
game controller):

* build without warnings; the six `fs_` tests;
* Home → Settings → theme and language → Home, then 800×600 and 1920×1080, with
  the keyboard, with the mouse (theme, language, tabs) and with the virtual pad
  (theme and language); both choices survived a restart;
* captures of Home and Settings in dark English and light Spanish at both sizes;
* the Local page and the file name, erase and skip dialogs fit at 800×600; focus
  returned to the card, button or row it came from; confirming twice on Erase
  left the save unchanged;
* arrows walked every control of Settings and the controls of Game files and
  Controls down to the footer; Netplay's card reached the netplay mode page;
* from the pages into a game, in two short muted windowed runs: a 2× scale set
  in Settings and the first file opened a 480×320 window and wrote
  `config.ini`; Local play with the aspect changed to 3:2 saved it and started
  four players on file 1 and three guests;
* the standalone file screen, drawn by a scratch harness;
* the maintainer's settings and save files were unchanged afterwards.

**Not checked:** a physical controller; the launcher in a visible window driven
by a person; DPI scales other than the development machine's; entering a netplay
room; the BIOS-mismatch and first-run setup prompts; installing a mod; capturing
a new binding on Controls; the slot number inside the single-player game; coming
back from a game to the launcher.

**Independent review (28 Nov 2026, `fsr-reviewer`, reading the code).** Four
faults the first walkthroughs had not covered, fixed the same day: focus jumping
to the header or Back after closing a list on a stock page (the pages' own focus
restore was removed; Dear ImGui's returns it); the Local page able to start with
an unreadable save, which ended the program (Start is now disabled and says
why); B or Escape while adjusting the volume also leaving Settings; and the
press that ends a binding capture also leaving the page. It also found netplay
pages flattened against the patch's own description (fixed). Checked again by
script: the list and Rename focus return, the unreadable save, B on the volume,
Escape cancelling a key capture, the main walkthroughs, one local launch and the
captures. The pad-button capture case was not reproduced: on this build the GBA
bindings page captures keys only.

**Left for phase 2:** the Local page's rows and sprites (done: see **Local play
page** below, which also replaces the dialog described above and in the beta).

### Local multiplayer beta (28 Nov 2026)

Maintainer's decision: prepare the launcher for a beta centred on local
multiplayer. The redesign of Controls, the sprites and the Esc menu are separate
blocks.

**Switches.** `src/fs_modes.h`: `kSinglePlayerOffered` and `kOnlineOffered`,
both `false`. Single player and netplay stay built and wired; setting them to
`true` is meant to bring them back (not built that way).

**What the player gets.**

* Home keeps the three cards. **Single player** and **Netplay** are disabled and
  carry **Coming Soon** (*Muy pronto*); **Local play** is the only choice and has
  the initial focus.
* A netplay page, whatever asks for it, goes back to Home.
* The Local dialog has a **Save files** (*Partidas*) button: files could only be
  created from the single-player card. It opens the file page to create, rename
  and erase, without Play; Back or Escape returns to the dialog.
* **Settings:** *Skip the launcher on start* is disabled and its saved value is
  kept; the Linear filtering row says it applies to single player and online
  only (coming soon).
* An interactive run without `--slot` always shows the launcher, also with
  `skip_launcher = 1` in `config.ini`, so an older configuration still reaches
  Local play.
* The standalone file screen (the launcher could not be shown) offers no Play,
  and its Online button is disabled with *Coming Soon*.
* The command line is not restricted: `--slot` (that file as single player,
  Local play disabled, the launcher skipped if so configured), `--no-launcher`,
  `GBARECOMP_NO_LAUNCHER=1`, `--rom` and the netplay flags keep their routes.

**Checked (28 Nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`)**, the same way as above,
on copies of the settings and the save:

* build without warnings; the six `fs_` tests;
* mouse: clicking the two closed cards does nothing; Local play opens;
* netplay views forced by script ended on Home;
* keyboard: left and right stay on Local play, Enter opens it, Escape returns the
  focus to the card, up and down move between the tabs and the card;
* virtual pad: the same with the d-pad, A and B, and Local play → Save files →
  B → dialog → B → Home. The physical controllers were hidden from the process:
  one was connected and the launcher listens to the first;
* a file created from Save files with the mouse on the test save, then offered to
  a player in the dialog;
* `skip_launcher = 1`: the launcher still appeared, and after a real local start
  (short, muted, windowed) the value was still 1;
* the disabled Settings rows; `--slot 1` (Single player enabled, Local play
  disabled); the Local dialog with four players and 16:9 at 800×600 in light
  Spanish; the standalone file screen in a scratch harness;
* Home in dark English and light Spanish at 800×600 and 1920×1080;
* the maintainer's settings and save files were unchanged by these runs.

**Not checked:** a physical controller on the beta build; the program falling
back to the standalone file screen; `--no-launcher`, the environment variable and
the netplay flags; a build with the switches on.

**Independent review (28 Nov 2026, `fsr-reviewer`, reading the code only;
nothing built or run).** No Critical, High or Medium fault. It stopped at its turn
limit once and reported on one continuation, with partial coverage: the stock
panels and Mods were not read in full, so that netplay starts only from netplay
pages is inferred; focus behaviour and a physical controller were not judged by
running; the *Checked* list above was not verified, nor PLAYTEST beyond its line
about creating a file. Regressions of the Local page and files, and the switches
back on (without reading `fs_slots_ui.h` itself), showed nothing.

* Low, fixed the same day (below): on the standalone file screen (the fallback)
  nothing gave **Multiplayer** the initial focus.
* Low, older than the beta, fixed the same day (below): that screen got the ROM
  only from `--rom`, which the fallback does not add, so without a `.sav` it could
  not create the first file.
* Reported as a possible netplay route, dismissed by reading: with
  `RECOMP_NETPLAY_LAUNCH` set, the GBA netplay host offers no `ingest_launch`, so
  the launcher refuses the record and quits.

**Fixes of those two (28 Nov 2026).** While single player is closed,
**Multiplayer** takes the first focus of the standalone screen. When there is no
`.sav`, `src/main.cpp` finds the ROM before opening that screen as `run_game()`
does (`rom.cfg`, else a file dialog), accepting only the supported dump, because
the new save is built from it. With a `.sav` nothing is looked up.

* Checked: build without warnings; the six `fs_` tests; in a scratch harness
  that draws the real screen in a hidden window, with injected keys and pad
  buttons, the initial focus, opening and closing Multiplayer, moving to the
  rows and back, and a first file created with the mouse (8192 bytes); the same
  steps without a ROM path create nothing. In the program, with the launcher
  forced to report "unavailable" under a debugger, the screen received the
  `rom.cfg` path when there was no `.sav` and none when there was; the run
  stopped before the window opened. The maintainer's settings and save files
  were unchanged.
* Not checked: the standalone screen seen and used inside the program; the file
  dialog (no `rom.cfg`, or one naming another file); a physical controller. If
  the dialog is cancelled, creating a file still fails with "ROM too small".
  These fixes have no independent review.

**Maintainer's test (28 Nov 2026)**, a visible window on a test copy with a
physical Xbox 360 controller: the six steps asked were reported to work (Home's
initial focus and the two closed cards; moving to the tabs and back; opening and
closing Local play with the focus back on the card; Save files and back; starting
a game with at least two players; **B** twice on the link screen back to the
launcher). The **Save files** button is approved. Note: that test copy holds no
log of a started local session and its Local settings file was not rewritten, so
the last two steps are the maintainer's report, not corroborated by that copy.

**First start without a save (28 Nov 2026)**, by script on a copy with no `.sav`
and no Local settings file, hidden launcher, injected mouse and a virtual pad:
Local play → three players, keyboard on player 3, no controller for player 2 →
Save files → a file created from the pad and the mouse → B → the dialog with the
same players and devices, the new file already given to player 1 → moved to
player 3 → Start. The session started (muted window) with `files guest,guest,1,
keyboard: player 3`, reached frame 1200 in the lobby and kept the settings; the
`.sav` was 8192 bytes. The virtual pad does not exist in the game process, so
that session reported no controller. Coming back from it was not exercised.
Returning from Save files keeps players and devices. In that build the files
given to players were assigned again from the first file in use; fixed later the
same day (below).

### Transitions (28 Nov 2026)

Maintainer's request: fluid menus on what already exists, minimal in both themes.
Controls, the sprites and the Esc menu stay separate blocks.

| What | Time | How |
|---|---|---|
| Focus ring | 120 ms | one ring glides from the old control to the new one |
| Cards and tab fills | 120 ms | fade in and out |
| Page change | 170 ms | the new page fades in and rises 8 units; the header stays |
| Tab underline | 170 ms | slides to the new tab |
| Dialog opening | 170 ms | fades in and rises 10 units over the dimmed page |
| Dialog closing | 150 ms | a copy of its last frame fades and drops |

Times are wall time (`src/fs_tween.h`), not frames, and unrelated to the game,
which does not run while the launcher is open. All durations ease out.

**Input never waits** (`src/fs_motion.*`). Focus and actions are Dear ImGui's and
happen at once; the transitions only change what is drawn, after the widgets. A
new target replaces the one in flight, so nothing queues. A closing dialog's copy
cannot be clicked or focused, is dropped if another dialog opens, and the focus is
already back on what opened it. Between two dialogs or pages the ring does not
cross the screen: it fades in at the new place.

**Back fixes.** Back on Home with nothing to close no longer drops the selection
(Dear ImGui hid it and the next confirm did nothing; the build before this one
did the same). A second Back while the Local dialog is returning from Save files
now cancels that return.

**Not animated:** drop-down lists, the stock launcher's own prompts, the
standalone file screen; the fill Dear ImGui puts on its own focused buttons still
changes at once, under the gliding ring. On Controls, Game files and Mods only the
ring, the page fade and the dialogs' transitions apply.

**Checked (28 Nov 2026)** in the real launcher, hidden window, copies of the
settings and the save, injected keys and a virtual pad: build without warnings;
the seven `fs_` tests (`fs_tween`: same result at any frame rate, no overshoot,
retargeting without a jump or a queue); captures of intermediate and final frames
of the ring, a page, and the Local, name and erase dialogs, in dark English and
in light Spanish at 800×600; rapid arrows ending on the last choice; Back right
after opening the Local dialog and right after opening Settings; open, close and
reopen on consecutive presses; two quick Backs from Save files; focus returning to
the card, tab or button that opened each; the test save unchanged. A clip of a
visible window (143 Hz display, captured at about 58 frames per second) shows the
route with the virtual pad: `build/diag/sala-phase1/beta/motion/` (not in the
repository). The maintainer's settings and save files were unchanged.

**Not checked:** a physical controller with the transitions; their look judged by
a person; mouse-driven use beyond clicks; DPI scales other than the development
machine's; capturing a binding on Controls again. A Back pressed while the confirm
button that opened a page is still held down is ignored (an older guard). No
independent review.

**Maintainer's test of the transitions (28 Nov 2026)**, physical Xbox 360
controller: pages and dialogs feel right; the focus ring advanced in small jumps,
as at a low frame rate. The earlier steps 5 and 6 may stand as reported and not
corroborated on that copy.

**Focus ring pacing (28 Nov 2026).** Cause, measured with a temporary trace in a
visible window on a 143 Hz display with a virtual pad: the stock launcher loop
waits up to 16 ms for an event before each frame and then for the display, so a
moving ring had a frame about every 25 ms (median 24.8, 5.9 frames per move) and
covered about half its way in the first step. Fix: while the ring or a highlight
is moving, `src/fs_motion.cpp` posts an event of its own so that wait returns at
once; durations, easing and input are unchanged, and so is the engine. After:
median 8.6 ms (90th percentile 9.3, longest 15.1), 14.4 frames per move, first
step about a fifth of the way; the ring never went backwards in 19 moves, before
or after; the median over all traced frames stayed at 25 ms. Without a wait for
the display (the hidden test window) those frames run as fast as the machine
allows while the focus moves. Dear ImGui's fill on a focused stock button still
changes on the first frame, ahead of the ring: kept, it is the immediate answer
to the press. Evidence: `build/diag/sala-phase1/beta/motion/` (not in the
repository). Not checked: a physical controller after the fix.

**Files kept from Save files (28 Nov 2026).** Coming back from Save files (Back or
B) the Local dialog keeps each player's file. Renaming keeps its player; erasing
an assigned file makes only that player a guest, also if another file is created
in its place; a file created there is given to nobody. Opening Local play anew
(Home, Settings) still gives player N the N-th file in use. Checked by script in
the real launcher on a test copy with two files: P1 guest and P2 on a file, there
and back; rename of P2's file; erasing P2's file with P1 on the other; erase and
create in the same place; a new opening afterwards.

### Mods closed in the beta (28 Nov 2026)

The maintainer approved the focus ring as it is after the pacing fix, tried with
the physical controller, and asked to close Mods too.

`kModsOffered = false` (`src/fs_modes.h`). The **Mods** tab stays; with the mouse,
the keyboard or a pad it opens a notice over the page shown (*Mods in
development* / *Mods en desarrollo*, **Got it** / *Entendido*) in the chosen theme
and language, with the focus on the button. The button, Escape and B close it:
the page stays and the focus returns to what opened it. The stock launcher's own
jumps to Mods (a ROM patch or a mod that cannot be prepared) are turned into the
same notice over the page the player was on. The transitions are those of the
other dialogs. Mods stay built; the command line is not restricted. This build
does not load mods in local play (`runtime.cpp` skips them for the launch type
local play uses; read, not run).

* Checked by script on a test copy: mouse, keyboard and virtual pad; closing with
  the button, Escape and B; the notice over Home, Settings, Controls, Game files
  and Save files, in dark English and in light Spanish at 800×600; a click outside
  leaves it open. The stock jump was forced from a debugger on Settings. Build
  without warnings, the seven `fs_` tests; the maintainer's settings and save
  files unchanged.
* Not checked: a physical controller; a real patch or mod failure; a build with
  the switch on. If a mod enabled earlier failed to be prepared, the player would
  get the notice and could not turn it off from the launcher (no mod is installed
  on the development machine). No independent review.

### Controls (28 Nov 2026)

Maintainer's request: replace the Game Boy picture with a map of the chosen
device, hints that follow the device in use, and tab buttons. The pictures and
the keyboard list described here were replaced the same day: see the visual
revision below.

**What can be bound.** Only the keyboard: `keybinds.ini` `[player1]`, read by
single player and by the local player who has the keyboard. Controller buttons
are fixed in the game (`src/fs_pad_map.h`, the table `src/fs_pads.cpp` reads);
local play also moves with the left stick. The page says so and offers no
controller rebinding.

**The page** (`src/fs_controls.*`, `src/fs_sala.cpp`). A choice of Keyboard,
Xbox, Switch Pro or PlayStation, kept while the launcher is open and changed only
by the player, whatever device navigates. Drawn, no image assets.

* Keyboard: the keys in use are filled and named, with the keycaps of the
  player's layout; inputs on keys outside the picture or without a key are listed.
  Below, one button per input captures a new key with the stock capture (Esc
  cancels, Backspace unbinds). **More keyboard options** opens the stock page
  (assign all in turn, restore defaults).
* Controllers: the pad with each used button, its printed name and the GBA input.
  In the game SDL names Nintendo's face buttons by their letters (the launcher's
  by-position hint is cleared when it closes: checked with a probe), so on a
  Switch Pro A is the right button; the launcher's menus confirm with B, the
  bottom one.
* Keyboard shortcuts (`config.ini` `[KeyMap]`) are now drawn in the page: as a
  panel of their own they sat below the edge, where arrows and the D-pad skipped
  them for Back.

**Hints.** The footer of every page shows Move, Confirm, Back and Tabs for the
device that gave the last input (a key or a click: keyboard; a button or stick:
its family by SDL's controller type, unknown pads as Xbox). The Settings note
about saving moved under its heading.

**Tab buttons.** LB/RB, L/R, L1/R1, and **Q/E** on the keyboard (added here so
that the keyboard has a tab key to show). No wrap-around; Mods shows its notice.
A press made with a dialog or a list open, while a control is being adjusted or
an input is being bound, stays there, also after that ends until the button is
released.

**Checked (28 Nov 2026)** by script on test copies, hidden window, injected keys
and virtual pads carrying Xbox One, PS5-family and Switch Pro USB ids (the
`pad:attach:<vid>/<pid>` test hook): build without warnings, the seven `fs_`
tests; captures of the four maps with their hints in dark and light Spanish and
dark English; rebinding, cancelling and clearing a key with only those lines of
`keybinds.ini` changed and `[player2]` untouched; a shortcut captured into
`config.ini`; the tab buttons across the tabs, at both ends, over the Mods notice
and the Local dialog, with a list open, with the volume being adjusted and during
a capture; the chosen map kept while navigating with another device; arrows and
the D-pad reaching the shortcuts. The maintainer's settings and save files were
unchanged. Captures: `build/diag/sala-phase1/beta/controles/` (not in the
repository).

**Not checked:** any physical controller on this page; real PlayStation and
Switch Pro hardware, including which button the game receives on each; a pad of
an unknown model; keyboard layouts other than the development machine's; holding
a tab button across the end of a capture; a rebound key used in a game. No
independent review.

### Controls, visual revision (28 Nov 2026)

**Maintainer's design assessment** of the page above: keep the Sala style and the
keyboard picture; give each controller its own front silhouette, modelled on the
Xbox 360, the Switch Pro Controller and the DualShock 4; keys show only their own
inscription; assignments in two titled columns. It is a judgement of the design,
not a test result. Controller rebinding is still undecided. Whether a key
rebound to **J** reaches the game as player 2's A is **pending the maintainer's
confirmation**.

* Controllers (`src/fs_controls.cpp`, drawn): one outline per model with its
  grips, sticks, D-pad (disc, plain cross, four arms), face buttons and middle
  buttons (Back/Start and Guide; –/+, Capture and Home; SHARE/OPTIONS, touchpad
  and PS). Nintendo's ABXY sit as on the pad. Each line ends on its button. The
  inputs are the same `kPadMap` ones.
* Keyboard: keys in use are tinted; the key of the assignment in focus or under
  the mouse is filled, the one being captured outlined. Under it, **Keyboard key**
  and **GBA control**, one row per input, which captures a new key; picture and
  table change in the same frame. The picture and the column titles stay at the
  top while the list scrolls under them, leave with the list's end, and return
  when arrows go back into it. Shortcuts keep their own section.

**Checked (28 Nov 2026)** by script on test copies, hidden window: build without
warnings, the seven `fs_` tests; each device at 800×600 in dark and light and at
1100×880 in dark Spanish, labels read on the captures; A rebound to J changing
only that line of `keybinds.ini`; down and up the list and into the shortcuts and
back with keys and a virtual pad; a click on the picture not reaching the rows
beneath. The maintainer's settings and save files were unchanged. Captures:
`build/diag/sala-phase1/beta/controles-v2/` (not in the repository).

**Not checked:** the maintainer's look at this revision; physical controllers;
likeness judged by someone holding each model; mouse-wheel scrolling over the
list. Arrows sent by a script with no frame between them skip past the list; with
one or three frames between them the way up ends on the same row as slow presses
(a held physical key or D-pad was not tried). No independent review.

### Controls: Xbox 360 and Switch Pro shells (28 Nov 2026, local multiplayer alpha)

**Naming:** from this entry the current stage is called the **local multiplayer
alpha**. Earlier entries, the capture folder `beta/` and one launcher string
("Not used in this beta") still say beta; they mean the same stage.

**Maintainer's design assessment** of the visual revision: the keyboard now shows
the link between a physical key and a GBA button well; keep it and the current
DualShock 4. Redo the Xbox 360 and the Switch Pro so that each can be told apart
**with the tab names covered**. That criterion is **pending the maintainer's
judgement**.

Drawn again in `src/fs_controls.cpp` after front photographs from Wikimedia
Commons, looked at only and not in the repository ("Xbox 360 Elite Controller",
"Xbox 360 Controller (8440887221)", "Nintendo Switch Pro Controller Zelda", a
special edition, and "Nintendo-Switch-Pro-Controller-FL").

| | Xbox 360 | Switch Pro |
| --- | --- | --- |
| Top edge | two humps with a dip | nearly straight |
| Underside and grips | one arch, rounded grips in one piece with the shell | flat, long grips as separate pieces behind a diagonal seam |
| Shoulders | band over each hump, rounded trigger | shallow bumper, flat slab behind |
| D-pad | cross raised from a disc | plain cross with four arrows |
| Sticks | mounds, four dots on the cap | wide rim, dished centre |
| Middle | Back, Start and a large Guide | –, +, Capture and Home |

Each line still ends on its button; the inputs, the hints and the other two
pictures are unchanged.

**Checked (28 Nov 2026)** by script on test copies, hidden window: build, the
seven `fs_` tests; seven keyboard and DualShock 4 captures identical pixel for
pixel to the previous set; both redrawn pads at 1100×880 and 800×600 in dark and
light Spanish, labels and line ends read on the captures. The maintainer's
settings and save files were unchanged. Captures, with both pads side by side at
the same scale (`comparacion-*`, `-tapada` with the tab names covered):
`build/diag/sala-phase1/alfa/controles-v3/` (not in the repository).

**Not checked:** the maintainer's judgement; physical controllers; likeness judged
by someone holding each model. No independent review.

### Local play page (28 Nov 2026, local multiplayer alpha)

Maintainer's request: local multiplayer in the launcher's own window, in Sala
rows, with each seat's picture and colour; the "beta" wording on screen becomes
"alpha"; the Switch Pro's –/+ line ends moved so that both signs read at 800×600.

**The page** (`src/fs_sala.cpp`) replaces the dialog over Home. Home's card and
the Settings link open it; Back, Escape or B return to Home.

* Title and **Players** 2–4 on one line; the chosen count takes the first focus.
* One row per active player: picture and **P1**–**P4** in the seat's colour (P1
  green, P2 red, P3 blue, P4 purple), the save file or **Guest (not saved)**, the
  controller, and **Keyboard**. A file or a controller serves one player, as
  before; holding a button of a row's controller outlines it and says *pressed*.
* Image size and aspect ratio on one line; **Start** and **Save files** at the
  bottom, beside warnings (no device, unreadable save, 4 players in 16:9) or else
  the help of the choice in focus.
* The first visit gives player N the N-th file in use. Later visits, from Save
  files, Home or another tab, keep the plan while the launcher is open; a file
  that is gone makes only its player a guest. After a game the files are assigned
  afresh, as before.
* **The tab buttons do nothing on this page**, and its hints do not show them: a
  button pressed to find out whose a controller is must not leave it. The tabs
  still answer the mouse. **B** on the controller that navigates still goes back.
* The standalone file screen (the fallback) keeps its Multiplayer dialog.

**Pictures** (`src/fs_link_sprites.*`), optional: `link_p1.png` to `link_p4.png`
(at most 64×64, transparent) in `local/sprites/links/` beside the executable or
one folder up; drawn with a whole number of screen pixels per pixel. A missing or
unreadable file leaves that row with its label only. They are the maintainer's
local files, derived from *Four Swords Adventures* "GCN Palette" sheets (the first
front-facing *Walking* frame, 16×26, the same place on the four) by a script that
is also in `local/`. **Never commit or distribute them.**

**Checked (28 Nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`)** by script on copies of
the settings and the save, hidden launcher, virtual controllers: build, the seven
`fs_` tests; three players with two controllers and a keyboard at 1100×880 and
800×600; four players at 800×600 in dark and light Spanish and dark English, the
four pictures and Start visible without scrolling, also with two warnings;
without pictures, and with two present and one unreadable; the pictures found one
folder up; *pressed* on the row of the second virtual controller (a temporary
change of the test hook held its button, then reverted); lists with a file taken;
the choices kept through Save files and Home; erasing an assigned file; LB/RB
staying and B leaving; an unreadable save disabling Start; no save; the Settings
link; the standalone dialog in a scratch harness. One local start from the page,
windowed and muted, closed after 15 s: the log read `3 players, files
guest,1,guest, keyboard: player 3`, the settings were kept and the test save was
unchanged. The Switch Pro at 800×600 in both themes; the keyboard, Xbox
and PlayStation captures compared were identical to the previous set. The maintainer's settings and
save files were unchanged. Captures: `build/diag/sala-phase1/alfa/local/` and
`.../controles-v4/` (not in the repository).

**Not checked:** physical controllers; the maintainer's look at the page; real
controller names, longer than the virtual ones; display scales other than the
development machine's; finishing a session started from the page and coming back.
No independent review. Found and not changed: the language row in Settings still
says Controls stays in English.

### Local play: identification, tabs and language note (28 Nov 2026, alpha)

Maintainer's request, replacing two points of the page above.

* **Tab buttons work on Local play again** (LB/RB, Q/E), except with a list or a
  dialog open, as on every page.
* **Identification uses one button**, SDL's *Back*, which the launcher gives no
  use: an **Identify** column names it for each row's pad (Back; View on Xbox One;
  SHARE, Create or Select on PlayStation; – on Switch). Holding it fills the chip,
  outlines only that row and says *pressed*; other buttons light nothing. The
  closed controller list shows number and name, to fit; open, it is as before.
* The plan is kept through Save files, Home and other tabs (as above).
* The language note names what is still in English in Spanish: the contents of
  Game files, More keyboard options, some key names, the stock launcher's dialogs
  and save errors (Netplay and Mods too, if offered). Its row grows with the text,
  and reaching it with arrows scrolls to the end of the page.
* "Beta" became "alpha" in the README and the playtest guide where they describe
  the current version.

**Checked (28 Nov 2026)** by script on test copies, hidden window, virtual
controllers: build, the seven `fs_` tests; *Back* held on the navigating pad and
on a second one lighting only its row without leaving the page (a temporary change
of the test hook held it, then reverted); *Y* held lighting nothing; the names on
four pad types, dark Spanish and light English at 800×600; RB and LB from Local,
and doing nothing with a list open (also E and Q); the language row in both
languages at 800×600; the Spanish Game files, keyboard options and save error
pages read to write the note. Captures:
`build/diag/sala-phase1/alfa/identificar/` (not in the repository).

**Not checked:** a physical controller (the maintainer's test follows); real
button reports of View, SHARE, Create and – pads, and whether Steam or a driver
takes one of them; the stock launcher's dialogs were not re-read. No independent
review.

### Local play: device activity icons (28 Nov 2026, alpha)

Maintainer's request: see at a glance which device is sending input.

* An **Input** column shows a controller icon in a row with an assigned controller
  and a keyboard icon in the row with the keyboard; with both, one over the other.
  Quiet at rest; the icon alone turns into a green badge while its device sends
  input. An assigned controller that is not connected shows the quiet icon.
* "Input" is **what the game reads** (`src/fs_activity.*`): the keys
  `keybinds.ini` [player1] gives the ten GBA inputs, and, on a controller, the
  buttons of `fs_pad_map.h` and the left stick past local play's dead zone
  (`pad_buttons`, now shared with the session). Other keys, X, Y, the triggers and
  the right stick light nothing; stick noise inside the dead zone lights nothing.
* Lit while held, and at least 200 ms from the start of a press; an SDL event watch
  catches a press that begins and ends between two frames.
* The icons only look. Keys and buttons that also navigate (arrows, Enter, the
  D-pad) light them while they navigate. Identification is unchanged: holding
  *Back* outlines the whole row (it is also the game's Select, so the pad icon
  lights too).
* To make room, the file list keeps a minimum width and the controller list is a
  little narrower: at 800×600 long controller names are cut sooner.

**Checked (28 Nov 2026, `FSR_LOCAL_IRIS=OFF`):** build and the eight `fs_` tests,
with the new `fs_activity` (virtual pads, pushed key events and a key-state array:
taps, holds, both devices at once, unused keys and buttons, stick noise, rebinding).
By script on test copies with A bound to J, hidden window at 800×600, virtual
controllers: controller on P1 and keyboard on P2, each alone, both, released, short
presses, noise, the stick, *Back*, dark and light; a row with both devices, four
players, English light. Held keys, buttons and sticks came from a temporary change
of the test hook, then reverted. Captures:
`build/diag/sala-phase1/alfa/entrada/` (not in the repository).

**Not checked:** a physical controller or keyboard (held keys were written into
SDL's key state), real stick drift, a launcher window without focus, display scales
other than the development machine's. No independent review.

### Local play: the players run on the spot (28 Nov 2026, alpha)

Maintainer's request, before the Esc menu: the Links of the Local play page run
all the time, with the same rhythm whether or not their devices are in use.
(30 Nov 2026: the optional local pictures described here and the rows are gone;
the cards read the Links from the player's ROM, below.)

* Optional local files, as before: `link_pN_walk0.png` to `link_pN_walk5.png` in
  `local/sprites/links/`. They are the six front-facing *Walking* frames of the
  "GCN Palette" sheets, on a 16×28 canvas with each frame's lowest row at the
  bottom, so the feet stay put and the body bobs one pixel in frames 2 and 5 as
  drawn. The four sheets have the same geometry. `local/sprites/derive_links.ps1`
  makes them. **Never commit or distribute them**, nor captures meant for
  publication that show them.
* A player without all six, of one size, shows the still `link_pN.png`; without
  that, the label alone.
* One clock for the four, 83 ms a frame (five frames at 60 Hz; the sheets give no
  timing), so a cycle lasts half a second and every row is on the same step, also
  one added later.
* The launcher's idle loop draws some 40 frames a second, which would show steps
  unevenly: as a change comes within 34 ms the page wakes the loop, so the display
  paces it. Not while the window is minimized.
* Still drawn pixel by pixel at a whole number of screen pixels (twice at 100%).
  Rows grew from 56 to 60 and the page's spacing tightened, so that four players,
  two warnings and Start fit 800×600.

**Checked (28 Nov 2026, `FSR_LOCAL_IRIS=OFF`):** build and the eight `fs_` tests;
by script on test copies with virtual controllers at 800×600: four players dark,
light with two warnings, and with the still pictures only. A 18-second clip of the
real launcher in a visible window (four players, P1 a controller, P2 the
keyboard; some 5 s at rest, then each, then both; input from a temporary change of
the test hook, then reverted). In its recording, sampled about 59 times a second,
the first and fourth pictures always changed together, and the steps measured
83 ms on average (67 to 88) both at rest and with input. Clip and frame sheet:
`build/diag/sala-phase1/alfa/links/` (not in the repository).

**Not checked:** the maintainer's view of the rhythm and the icons; processor use
of the page with the added frames; display scales other than the development
machine's, refresh rates other than its own; a physical controller while the
pictures run. No independent review.

### Local play: pause menu (28 Nov 2026, alpha)

*Its layout was replaced on 2 Dec 2026: see "pause menu redesigned" below. The
behaviour recorded here (no GBA runs while it is open, Escape or B one step back,
the release gate, settings for the session only, the confirmation) is kept.*

Maintainer's request: Escape pauses every player and opens a Sala panel in the
game's window, over the picture, with Resume in focus, the display settings
available during a game, and the way back to the launcher behind a confirmation.

**Before:** in a local session Escape closed the whole program (the engine's
window takes it as "quit").

* `src/fs_pause.{h,cpp}`, drawn with Dear ImGui in a context of its own through
  the engine's `HostWindow::set_host_ui()` (patch 0007). Theme and language are the
  launcher's (`fsr_launcher_ui.ini`).
* While it is open **no GBA runs** and the window gets no key, button or hotkey.
  Escape or B goes one step back: out of the confirmation, else to the game.
  Keyboard, mouse and every connected controller move in it. Controllers do not
  open it: it opens with Escape only.
* **Release gate** (`ReleaseGate`, `src/fs_pads.h`): what a player holds as play
  resumes, such as Enter (Start) or A that chose Resume, does not reach the game
  until released.
* Settings, **for the session only** (nothing is written): fullscreen, window size
  (1×–6×, windowed), image size, screen colour model, frames a second in the title
  bar. Not offered: the aspect ratio (the 16:9 views are set up at the start),
  linear filtering (local play draws its own picture) and volume (not asked for).
* **Back to the launcher** (Cancel selected) ends the session as a quit from the
  game does, merging what was saved. Without a launcher (`--local`) the button
  closes the game and says so.
* A window too short for the panel at a readable size scrolls it with the focus.

**Checked (28 Nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`):** build and the eight
`fs_` tests (the release gate in `fs_pads`). On test copies:
* The same recorded inputs and starting save, to frame 1,900, without the menu and
  with it opened twice in the middle (frames 999 and 1,198): final picture, input
  record and save **identical**.
* From the launcher, hidden windows, injected keys and a virtual controller, through
  a temporary test hook then reverted: opened in a stage, moved, changed image size,
  screen model and window size, resumed holding Enter and later holding A (neither
  reached the game; a later press did), B and the D-pad, Cancel selected, Escape
  cancelling, confirmation reopening the launcher with the Local choices kept; dark
  Spanish. Light English, a 642×214 window scrolling, replayed without the launcher.
* The final executable, unchanged, in a visible window sent a Windows Escape key
  message: opened, then closed, the game going on.

Captures: `build/diag/sala-phase1/alfa/pausa/` (not in the repository).

**Not checked:** a physical keyboard or controller by a person; changing fullscreen
from the menu; the FPS readout; four players or 16:9 with the menu; display scales
other than the development machine's; leaving while the game is writing its save
(the end of a session merges it as closing the window does); a controller lost with
the menu open. No independent review.

**Maintainer's test (30 Nov 2026).** The maintainer finished the pause menu test
and reported that **everything worked well**; the report does not say what was
tried. Copy `local/prueba-pausa/` (not in the repository): the 28 Nov executable
(same SHA-1 as `build\`), the maintainer's settings with Local play set to 2
players (controller 1 as P1, keyboard as P2) and a copy of the save. Read from
its session `2026-11-30_11-03-35` (3:2, 4× fit, borderless fullscreen, screen
raw, file 1 and guest):

* The menu opened ten times, frames 2323–8545; every 600-frame sample from 1800
  to 8400 has both players in a stage (mode 2, stage 4). It opens with Escape only.
* Changed from the menu: screen colour model; image size to integer and back to fit
  (both gave 960×640 views here); fullscreen off and later on; the FPS readout on.
  The window size was not changed.
* Back to the launcher was confirmed at frame 8545 and the launcher opened the
  controller again. The test save and the original settings and save were
  unchanged (SHA-1).
* Inputs: P1 used several buttons, P2 only Start (three presses). No game button
  was held at any opening; the next recorded input came 35–143 frames after each
  resume that had one. The record holds only what reaches the game: it does not
  show whether the release gate acted, which device moved in the menu, or what was
  selected in the confirmation.

Seen in that log, not reported by the maintainer:

* The session began with no controller, although the launcher had opened it; P1
  got it between frames 582 and 600. The event step stalled 121.3, 115.5, 411.8,
  172.1 and 127.7 ms at frames 532, 545, 577, 582 and 673. Cause not established.
* Windowed from the menu, the window was 1928×640 on a 1920×1080 display (4×, 2
  players), 8 pixels wider than the screen. What that looked like is not recorded.

A `build\` session of 29 Nov (4 players, no controller, in the lobby, mode 9) also
shows the menu used for the FPS readout, image size, fullscreen, screen model and
the confirmed return; no verdict was reported for it.

**Still not checked:** the menu in a stage with four players, or in 16:9; a
controller lost with the menu open; leaving during a save write; other display
scales; the window-size setting used by a person. No independent review.

### Local play: pause menu redesigned (2 Dec 2026)

Maintainer's request: a wide panel in the game's window, the game stopped and
slightly dimmed behind it, organised like the reference menu of Ship of Harkinian:
a header with **Paused** and **Resume** (in focus when it opens), the categories
**Game** and **Display** on the left and the options of the selected one on the
right; Sala's font, colours, focus ring and transitions; keyboard, mouse and
controller; the hints of the device in use; Esc and B as before; the button that
confirmed Resume released before the game reads it again.

* **Panel.** 780×500 layout units, scaled to the window (0.75× to 1.75×, the
  window's height over 720 above 1×): 780×500 pixels at 800×600, 1170×750 at
  1920×1080. Centred, its background 82 % opaque (`kPanelAlpha`) over a 40 % black
  dim of the whole window (`kDim`). A window too small for it scrolls the options.
* **Header.** *Paused* with a line under it (every player is paused, or the player
  whose controller is missing) and **Resume** on the right, in the accent colour,
  focused on opening.
* **Game.** *Back to the launcher* (*Quit the game* when there is no launcher). A
  dialog over the panel asks for confirmation with **Cancel** selected and the
  confirming button in the warning colour.
* **Display.** A badge *This session only* and a line: lost when going back to the
  launcher or closing the game, the launcher's Settings do not change. Group
  *Window*: Fullscreen, Window size (1×–6×, windowed only), FPS in the title bar.
  Group *Image*: Image size, Screen model. The same five settings as before; the
  aspect ratio is chosen before starting (said under the list). The category and
  its page are kept between openings of one session.
* **Navigation.** Explicit, not Dear ImGui's by screen position, which depended on
  the route taken (a row beside a taller control was not always reached): up and
  down walk the controls of a column in order, right goes from a category to its
  options and left comes back, left and right step the values of Window size and
  Screen model, Q/E or LB/RB switch category, a click works everywhere. Esc or B:
  out of the confirmation, else resume. Keyboard, mouse and every controller move
  in it. The footer shows the device in use (keyboard, Xbox, Switch, PlayStation)
  with *Categories* for Q/E. The focus is given to a control right after it is drawn
  (`ImGui::SetFocusID`); `SetKeyboardFocusHere` did not take effect when it came in
  the same frame as a left or right press.
* **Transitions** of Sala (`src/fs_motion.*`, `src/fs_tween.h`, wall time): the focus
  ring glides (120 ms), the options page fades in and rises when the category
  changes (170 ms; the header and the category list stay), the confirmation fades
  in and rises (170 ms) and out (150 ms), and the panel itself fades in and rises as
  it opens (170 ms). Closing is immediate: the game must resume at once.
* **Release gate** (`ReleaseGate`): unchanged. It is armed whenever the menu closes,
  by Resume, Esc, B or a click, and keeps from the game what a player holds until
  it is let go.
* Files: `src/fs_pause.{h,cpp}` rewritten; `fs_motion` took an optional argument to
  leave the launcher's loop alone, and `fs_controls` an optional word for the
  Q/E hint.

**Test aid.** `FSR_PAUSE_SCRIPT` drives the menu in a headless session
(`SDL_VIDEODRIVER=dummy`: software renderer, a window of any size) through
commands one step (a presented frame) apart, `;` separated: `wait:N`, `size:WxH`,
`open`, `close`, `escape`, `key:Down|Up|Left|Right|Return|E|Q`,
`pad:Down|Up|Left|Right|A|B|L1|R1`, `device:keyboard|xbox|switch|playstation`,
`category:0|1`, `launcher:1|0`, `click:X,Y` and `shot:PATH` (a BMP of what the window
shows). With it set the menu also writes to stderr which control has the focus and
what each press did. Nothing runs without the variable.

**Checked (2 Dec 2026, Windows, `FSR_LOCAL_IRIS=OFF`).**

* Build without warnings; the nine `fs_` tests.
* Headless sessions with two guests on a real stage (the first one, from frame
  about 2,400; frame 2,724 with the menu): captures of Display and of Game at
  800×600 and 1920×1080, in English and in Spanish, dark; 800×600 Spanish light.
* Same inputs and save with the menu opened twice (frames 2,702 and 3,003, with
  keys, a category change, Enter on a control and Esc) and never: the final picture,
  the input record and the save are **identical**; the game does not run while it
  is open.
* Focus by keyboard (every control in both directions, the ends where nothing is
  beyond, Left from a plain row to its category, Right into the page, the value
  steps, Q/E) and by controller commands (D-pad, A, B): as listed above. The
  confirmation: Cancel focused, Right and Left between its buttons, Esc and B closing
  it with the menu still open, confirm ending the session.
* Resume by Enter, by A, by Esc, by a click on it and by B: five openings, five
  closings.
* **Duration of the changes.** All five settings changed from the menu in one
  session (fullscreen on and off, window 4×, FPS readout, whole-number image size,
  the *unlit* model), each applied and logged; `config.ini`, `fsr_local_settings.ini`
  and `keybinds.ini` byte for byte and in time unchanged.
* **From the launcher**, in one visible game window (a few seconds, no sound): Local
  play, two guests, Start, the menu at frame 242, Game, *Back to the launcher*, the
  confirmation (Cancel selected), confirm: *back to the launcher confirmed*, the
  launcher shown again; both `.sav` files unchanged. `config.ini` has the same
  settings after it (the launcher rewrites that file when it starts; the bytes
  differ in line endings only).

**What the captures show** (a reading of mine, not the maintainer's): at 1920×1080
the options read well and the stage stays recognisable through the panel; at
800×600 the panel nearly fills the window and the stage, a band across the middle,
shows faintly behind it, and the small grey note lines over bright parts of the
picture read least well. At 90 % opacity the stage was less recognisable at both
sizes; at 80 % more. The footer's hint chips keep their fixed size, so they look
small at 1080p. Captures: `local/prueba-dos/capturas/f800*.png`, `f1080*.png`
(not in the repository).

**Not checked:** a physical keyboard or controller by a person (the controller
commands are Dear ImGui keys with the backend's gamepad flag set by the test aid,
not SDL pad events); the confirming button held at resume (the gate is unchanged
and covered by `fs_pads`, not exercised end to end here); four players; 16:9; other
display scales; a controller lost with the menu open; fullscreen from the menu on a
real display (the headless display is 1024×768); how it looks to the maintainer. No
independent review.

### Local play: game volume in the pause menu (2 Dec 2026)

*Why.* The maintainer reported (second-hand, from a friend's computer) that candidate 2
started with the sound very loud and the match had to be left to lower it. The launcher
started at 100% and the pause menu had no volume.

*What.* Pause → Game has a *Game volume* slider (Spanish: *Volumen del juego*), 0–100%
with the value shown, above *Back to the launcher*, under a *Sound* heading.
It is the launcher's own volume: `config.ini` `[Launcher] volume`, the key the engine's
launcher seam reads and writes (`src/fs_volume.{h,cpp}`; every other line of the file is
kept as it is). The slider applies to the window at once (`HostWindow::set_volume`, a gain
on the pushed samples), so what is heard after Resume is the new level; it is kept in
`config.ini` once the player lets go of it (not at every step of a held key or a drag) and
when the session ends; the launcher loads that file whenever it opens, so it shows the same
percentage on return and after restarting the program. A write that fails is logged and
shown under the slider; the volume still applies for the session.

*Default.* A new installation, with no `volume` in `config.ini`, is given 50% before the
launcher opens (`fsr::volume::seed_default`, in `main()`, launcher starts only). A stored
volume is always respected, 0% and 100% included, so an installation that already saved 100
(every candidate-2 user who started a game from the launcher) keeps it. The engine's own
default (100) is unchanged; it still applies to `--local` runs without the launcher, which
start from `--volume`.

*Controls.* Mouse: a press or drag that begins on the track sets the value; a click
elsewhere on the row starts adjusting. Keyboard and pad: focus the row, Enter or A starts
adjusting (the value shows ‹ n% ›), Left and Right change it by 5, and the arrows move no
focus meanwhile. Enter, A, B or Escape finish adjusting and leave the focus on the row, the
menu open and the game paused; a further Escape or B resumes, as before. Not adjusting, Left
goes back to the categories as on every other row. The volume hotkeys keep changing the
window's volume during play (the menu follows them while closed) but are not stored.

*Seen* (2 Dec 2026; a build of the committed tree plus this change, a copy of the candidate
2 folder with saves 1 and 4, ROM read in place, audio written by SDL's disk driver, the
pause menu driven by `FSR_PAUSE_SCRIPT`; the scene is the lobby's, frame ~900, not a stage):
- A folder with no `config.ini`: it wrote `volume = 50`; Settings showed 50%.
- Menu opened at frame 902, 50→20 by keys (45, 40 … 20 logged), kept, resumed: *pause menu
  closed* at frame 902. Against the same session with no change, the changed run's audio
  after the pause measured **0.400** of the control's RMS (20/50; before the pause 0.999).
- Leaving by *Back to the launcher*: `config.ini` `volume = 20`, and the launcher, back in
  the same process, showed 20%.
- Escape while adjusting: menu still open, focus ring on the row; Left then went to the
  categories without changing the volume. The same with a pad's B and D-pad (Dear ImGui key
  events set by the test aid, not SDL pad events). A click on the track set 70.
- To 0% and out; a new process with 0% stored: the session's audio peak was 0 (50%:
  about 9,800), and the launcher showed 0%. Spanish labels seen.
- Tests: `fs_volume` (text and file cases, the default, stored values left alone, a failed
  write); ctest `fs_` 9 of 9 in the clean clone, 10 of 10 in the working tree (with `fs_iris`).

**Not checked:** anything heard through speakers or by a person; a real controller; a mouse
drag (only a press and release); a stage instead of the lobby scene; a read-only program
folder (only the unit test's failed write); `--local` without the launcher; three and four
players, 16:9 and other window sizes with the new row; independent review.

### First start and game files, walked through (30 Nov 2026)

Maintainer's request: see what a player meets on a clean copy before the flow is
changed. **The program was not changed.** The 28 Nov executable with `assets/`, in
new folders under `local/prueba-arranque/` (not in the repository; captures in
`capturas/`), launcher hidden, `LNG_SCRIPT`, physical controllers hidden from the
process, no audio. The Windows file dialog was **not** shown: a gdb breakpoint on
`launcher_try_pick_file` returned the path, and the program's own code did the
rest. Wrong files were made from zeros and text; the ROM and BIOS were opened by
the program only. Default window 1100×880.

**Works.**

* First start: Home, focus on Local play. Without files, Local play goes to Game
  files with *Choose your game ROM and GBA BIOS first.*
* A wrong ROM says *ROM not recognized* with the reason; a file starting like a ZIP
  and named `.gba` asks to extract it. The right ROM says *ROM verified*.
* ROM and BIOS are remembered after closing without playing; Local play then opens.
* Without a save both players are guests; Start opened a windowed session (save
  path set with `--save-path`), both GBAs were in the lobby (mode 9) at frame 1200,
  and closing the window ended it.
* With the keyboard at the default size, one, two and three presses of Down reach
  Browse For ROM, Import and the BIOS Browse button.

**Where a player can get stuck.**

* **A wrong BIOS is refused with no message** (wrong size, wrong content, and over
  a good one, which is kept). Read in the code: the GBA System panel does not draw
  the reason the model holds.
* **A remembered or preset BIOS path that is not usable** (a file with wrong content
  named in `bios.cfg`; the repository's `game.toml` beside the program, naming a
  file that is not there): Local play opens normally and Start shows *BIOS not
  ready to Play*, which speaks of a build, a disc, a toolchain and OpenBIOS.
  *Generate & rebuild* is disabled. In the first case *Use OpenBIOS* cleared the
  BIOS with no message (`bios.cfg` removed) and the next Start went to Game files.
* With that `game.toml`, the first visit to Game files also reports *ROM
  unreadable… moved or deleted* for a file the player never chose.
* The ROM message asks for *The Legend of Zelda: Four Swords (USA)* and a SHA-1; it
  does not name the cartridge, *A Link to the Past & Four Swords*.
* With both files accepted, the *Choose … first* notice stays on screen, the BIOS
  shows only its path (no verified mark) and the page offers no step on to Local
  play (the Play tab or Back).
* At 800×600 the BIOS row is below the visible page; Down goes from Import to Back
  and the page does not scroll (keyboard; the virtual pad ended on Back too). Other
  key combinations were not tried.
* Nothing on Home says files are needed; on Game files the focus starts on the tab,
  not on a button.
* **Save location.** Without `game.toml` the save is the ROM's name with `.sav`,
  beside the ROM: this clean copy listed two files from a `.sav` already there while
  Game files said *no save yet* (read in the code: that row is given the fixed
  default path). With `game.toml` it is `saves/` beside it (read in the code).
  *Update 2 Dec 2026:* without `game.toml` it is now `saves\` in the program's folder
  (see section 8.1). Seen in an extracted candidate ZIP, normal start, no arguments:
  files 1 and 4 created and file 4 renamed and reopened, main `.sav` byte-identical
  where it should be; a regular file named `saves` gave "Progress cannot be saved:
  cannot create the folder <path>: Not a directory" with Start disabled (at 800x600 the
  line is cut and the page scrolls; at 1100x760 it shows whole). Not seen: a failure
  while a session is running (title and dialog detail), a clean Windows machine, a real
  double-click.

**Not checked:** the Windows dialog itself; mouse or controller used by a person; a
machine without MSYS2; a remembered BIOS whose file is gone (by the code it is
dropped and shown as required); creating a first save on this copy; returning to
the launcher from the session; Spanish (these panels are in English, above);
non-ASCII paths. No independent review.

### Game files in the Sala style (30 Nov 2026)

Maintainer's request: a new player learns which ROM is needed, sees when it is
accepted and can go on to local multiplayer from the same page. It replaces the
stock panels on this tab.

* A card names the cartridge (*A Link to the Past & Four Swords*, USA, `AZLE`, an
  unzipped `.gba`), asks for a copy of the player's own cartridge and gives its
  SHA-1.
* A second card shows the chosen file's state, with a mark of its own and not by
  colour alone: none yet; **accepted** with the file name; or not accepted, with
  the file name and one of three reasons (compressed archive; unreadable; any
  other file). *Choose ROM* opens the launcher's own picker
  (`launcher_backend_browse_rom()`, added to the recomp-ui patch); *Copy details*
  copies the launcher's English report.
* **Continue to local multiplayer** is enabled once the file is accepted and opens
  the Local page. Right after an accepted pick it takes the focus; without a ROM,
  Single player and Local play arrive here with the focus on *Choose ROM*.
* The earlier notice *Choose your game ROM first* is gone from the default build.
* **Save import and clear.** The stock save row names a fixed file
  (`saves/four_swords_usa.sav`). The page offers the stock panel (*Import or clear
  the save*, in English) only when that is the file the game uses, as with the
  repository's `game.toml`; a copy without it, as a player's, has no such button.
  Where the save lives is unchanged and still pending. The maintainer decided to
  keep it this way (30 Nov 2026).
* The `FSR_FREE_BIOS=OFF` build adds the stock BIOS row under the ROM card (not
  built).
* Spanish: the page is translated; the stock save panel and the picker's built-in
  fallback stay in English, and the language note says so.

**Checked (30 Nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`)** at 800×600, by script on
new folders, launcher hidden, physical controllers hidden, no audio: build and the
eight `fs_` tests; the patch on clean pinned recomp-ui sources gives the files in
use. Spanish and English with the keyboard: no ROM, a file starting like a ZIP, a
wrong file, a missing one, a cancelled pick, the accepted ROM, Continue, Escape
and the tab again. English light with the mouse and English dark with a virtual
pad, both to the Local page. Spanish reopening with the ROM remembered, arrows
down the page and the language note. Spanish and English with `game.toml`: the
save button, the stock panel and the way back; Spanish with that file naming a ROM
that is not there. Nothing needed scrolling on Game files. The maintainer's
settings and save files were unchanged. The file dialog was answered, and the
clipboard intercepted, by gdb joined after the start: launching the program under
gdb that evening often left the hidden launcher waiting (cause not established; a
run without gdb did not stall). Captures: `local/prueba-sala-archivos/` (not in the
repository), which also keeps the previous executable in `antes/`.

**Not checked:** the Windows dialog itself; a person, a physical controller or a
visible window; pressing Start after Continue on this build (the walk to a stage
in section 8.2 used the previous one); the stock panel's Import and Clear; the
built-in picker; the `OFF` build; Linux; other display scales; non-ASCII paths.
No independent review. Seen again: without `game.toml` the Local page lists the
files of a `.sav` already beside the ROM.

### Local play as player cards: exploration (30 Nov 2026)

Maintainer's request: explore one card per player (layout in the manner of Castle
Crashers, drawn in the Sala style), and first find out whether each card can show
the green, red, blue or purple Link read locally from the ROM the player already
chose. GameCube sheets stay out of the public package. **Nothing in the program
changed.**

**How it was found.** `FourSwordsLinkProbe`, four guests, into the tutorial
stage; memory dumps for the sprites, and a temporary trace in the probe, removed
afterwards, on the writes to video memory and palettes. The ROM was loaded by the
program only. The engine's `GBARECOMP_DMA_WATCH_ADDR` showed that these tiles are
not copied by DMA.

**Found** (USA ROM, SHA-1 `a272055a…`; addresses as the console sees them, file
offset = address − `0x08000000`):

* The four Links use **the same pictures**: identical in all 60 consecutive frames
  compared while the four got the same walking input. Each player has an OBJ
  palette (banks 7–10: P1 green, P2 red, P3 blue, P4 purple) and 32 tiles of its
  own in video memory (from tiles 0, 32, 64, 96).
* Tiles are **uncompressed 4bpp**, copied from the ROM with `CpuFastSet`; the
  1,408 words checked equal the ROM at the traced address.

  | Pose, facing down | ROM address | Tiles |
  |---|---|---|
  | idle | `0x084526D4` | 7 |
  | first step | `0x08452CF4` | 12 |
  | walk loop, 9 poses | `0x08452E74`, `0x08452FB4`, `0x084530B4`, `0x084531B4`, `0x084532B4`, `0x08453434`, `0x08453574`, `0x08453674`, `0x08453774` | 10, 8, 8, 8, 12, 10, 8, 8, 8 |

* Each walking pose lasted **3 game frames**; after the first step the nine of the
  loop repeated every 27 frames. Little more than one loop was seen before the
  Links met a wall.
* Palettes: **four of 32 bytes** at `0x0844DD74`, `0x0844DD94`, `0x0844DDB4`,
  `0x0844DDD4` (P1 to P4), loaded through EWRAM at stage start; colours 1–15 of
  each equal what the screen used. Only colours 3, 4, 5 and 7 (and the transparent
  0) differ between players.
* All poses of the nine, the idle one and the four colours fit one 18×25 canvas
  with the feet in place.

So the launcher could read about 3 KB from the verified ROM at fixed addresses,
decode them in memory and draw them, with nothing written to disk or shipped.

(Answered later the same day, next section.) **Not found out then:** where the ROM keeps how the pieces of each pose are placed (read
here from OAM; the program needs it, from a traced table or as numbers in the
source, which would be data taken from the game and is a decision for the
maintainer); other directions and actions; whether another ROM state uses other
palettes (irrelevant to reading fixed addresses, not checked); a full second walk
loop.

**Mock-ups** (HTML drawn by a headless browser, not the launcher):
`local/prueba-tarjetas/maqueta/`, four players at 1920×1080 and 800×600, plus an
800×600 variant with an emblem in the seat's colour instead of the character (in
this version the fallback is the label P1 to P4), for
when no picture is wanted or readable. Four cards in the 1180-wide column, each
with seat and colour, picture or emblem, save or guest, controller, keyboard
button, activity icons and the identification button; Players, Image, Aspect
ratio, Start and Save files stay. The HTML files animate the walk on one clock for
the four, whatever the devices do. They hold game pictures: **never commit or
distribute them**. Proposed and not drawn: with 2 or 3 players, the other cards
dimmed in place. Awaiting the maintainer's review; arrow and pad navigation
between cards is not designed in detail. Light theme and English not drawn.

### Local play: four player cards (30 Nov 2026)

The maintainer approved the row of four cards, at 800×600 too, asked first how the
game places the pieces of each pose and, if the walk could be rebuilt from the
player's validated ROM, to implement the cards.

**How the game places them.** Nothing is computed beyond adding the character's
position: it follows tables in the ROM. Found with a temporary trace in the probe
on the writes of the sprite buffer, the animation fields of the player's object and
the recompiled code that reads them (`0x08000CFC`, `0x08003870`–`0x080038B2`); the
probe's source was restored afterwards.

| Table (USA ROM) | Address | Layout |
|---|---|---|
| Animations | `0x08003228` | per sprite, then per animation, a list of 4-byte steps: frame, time in game frames, settings, flags; flag `0x80` ends it and a 16-bit number of bytes to go back follows |
| Frames | `0x080034E8` | +0 offset of the tiles; +`0x10` a table per frame: tile count, first tile |
| Graphics | `0x0844DD74` | starts with the four players' palettes; tiles at this plus the offset |
| Pieces | `0x0862F52C` | per sprite, then per frame: a count and 5 bytes a piece: signed x, signed y, shape-size-flips-tile high bits, tile, palette |

Link is sprite 0 and the walk facing the viewer is animation 6: frames 7 to 16,
3 game frames each, going back 36 bytes, so **frame 7 plays once and frames 8 to
16 repeat** (27 frames). That is the game's data, and matches what was observed.

**In the program.**

* `src/fs_link_portraits.{h,cpp}` follows those tables in a cartridge image and
  refuses anything unexpected without reading past it. Only addresses are in the
  source; no pixel, colour or piece position of the game is.
* `src/fs_link_sprites.{h,cpp}` reads the chosen ROM, **only if its SHA-1 is the
  expected one**, and draws each seat's Link at a whole number of screen pixels,
  all four on one clock. Nothing is written to disk. If it cannot, each card shows
  the label **P1 to P4** in the seat's colour, drawn with the interface font;
  saves and Start work as usual. The checks below were made with a **Pedestal
  emblem** in that place (a symbol that comes from Recraft, as the maintainer said
  on 1 Dec 2026); its **permission to distribute is still to be checked**, so the
  emblem and its data stay out of this version, and the label has not been seen
  on screen.
* The optional pictures from GameCube sheets are no longer read.
* Cards: seat and portrait, save or guest, controller (number over name),
  keyboard, activity icons, identification button (holding it outlines the card in
  the seat's colour). The repeated texts of the mock-up are gone: no heading words,
  and the keyboard is named once. A playing seat with nothing to move it says
  *Connect a controller or assign the keyboard* on its card; the count of such
  players under the cards was removed.
* With 2 or 3 players the other cards stay, dimmed, with *Not playing*; they hold
  no control, so keys and pads cannot reach them. Their portraits keep walking
  (changed on 1 Dec, next section).
* The cards take the height left; on this page the footer is 52 units instead of
  62. At 800×600 the portraits are drawn at 4×.

**Checked (30 Nov 2026, Windows, `FSR_LOCAL_IRIS=OFF`).**

* Build; nine `fs_` tests, with the new `fs_link_portraits` on an invented image.
* The decoder, run on the real ROM, against the sprites the game had put in video
  memory: **36 of 36 pictures equal pixel for pixel** (nine poses, four colours).
* Captures of the launcher at 800×600 (light, English): every card showed each of
  the nine poses, the four in step, pixel for pixel in its colour.
* Copies outside the project holding the executable, `assets/` and `licenses/`,
  launcher hidden, physical controllers hidden, no audio. The ROM stayed in its
  folder (copying it was not permitted) and the save was a path inside the copy,
  so no other game file was used. ROM chosen through the dialog (answered by gdb
  joined after the start), Continue, four players, Start: a **visible** window,
  recorded inputs, all four in a stage at frame 2400.
* Virtual controllers: activity on each pad and the keyboard, the held
  identification button (a temporary test hook, then removed), the
  disconnected-pad warning, 800×600 and 1920×1080; 2 and 3 players with arrows
  staying off the dimmed cards.
* Fallback, with gdb making the decoder fail once: emblems (the local version; the label of this one was not drawn in that check), saves changed with the
  mouse, and Start into a visible session with a copy of the save (unchanged).
* The executable holds no path to `local/` pictures.

Captures: `local/prueba-tarjetas/capturas/` (not in the repository).

**Not checked:** a person; physical controllers and their real names (long ones
are cut); the mouse over every control; pad navigation of the cards beyond the
paths tried; other display scales; a real ROM or file for which reading fails
(only the forced failure); processor use; Linux. No independent review. The
emblem's shapes stay in the maintainer's working tree and out of this version: it
comes from Recraft (maintainer, 1 Dec 2026) and **permission to distribute it is
still to be checked**, before publishing. The label that replaces it was not seen.

### Local play: cards, shadow, edge and poses (1 Dec 2026)

The maintainer's manual session on the cards (their comment covers **the visual
presentation only**) found Link's oval shadow reaching below the portrait, towards
*Save file*, and asked for the colour strip and the card to look like one piece
with aligned corners and visible focus, and for the animation to follow the state
of the seat. The test copy of that session holds no local session log, so no game
was started from it; the original save and settings were unchanged.

**Causes.** The shadow's half height was larger than the room left under the feet.
The 6-pixel strip was drawn as a shape of its own, which Dear ImGui rounds with at
most 5 pixels, against the card's 14.

**Now.**

* The feet stand above the bottom of the stage by the shadow's half height plus a
  margin, and the shadow is clipped to the stage. To keep Link at 4x at 800x600,
  the top gap and the two lists gave up 4 units.
* The strip is the top 6 units of the card's own rounded shape; the identification
  outline runs just inside that shape.
* The two list labels sit 3 units higher: the focus ring crossed their lower part
  (it did before this change too).
* A seat that does not play: dimmed Link **standing**, facing the viewer. A playing
  seat with nothing to move it: standing, in colour, with its warning. A playing
  seat with the keyboard or a connected controller: **walking**, input or none. This
  replaces the 30 Nov behaviour, where every card walked. **Changed again later
  that day** (next section): devices no longer decide the pose.
* Standing is the **first picture of animation 2** of the same tables; the game goes
  on to blink, which is not shown. Same canvas as the walk (18x25), so the size and
  the place do not change.
* A change of device made on the page redraws it at once.

**Checked (1 Dec 2026, Windows, `FSR_LOCAL_IRIS=OFF`; launcher hidden, physical
controllers hidden, no audio, the ROM left in place, saves inside the test folder).**

* Build; nine `fs_` tests; the invented image now covers the standing picture.
* Product decoder on the real ROM against the game's video memory in the probe's
  earlier dumps: walk **36 of 36** equal pixel for pixel; standing equal and in
  place relative to the shadow for all four players (12 dumps each).
* Recorded launcher pictures at 800x600 and 1920x1080, covering the nine walking
  poses and the standing one: smallest margin under the feet **9 / 28 pixels**,
  under the shadow **4 / 14**; nothing but the card's colour just below the stage.
* Clean build, scripted: only the keyboard seat walking; a controller connected
  (that seat starts to walk); keyboard moved to another seat; keyboard unassigned;
  controller moved by its list. Each seat walked or stood as above.
* Disconnection and the held identification button, with a temporary hook in the
  launcher's script runner (also used to record the frames), removed afterwards;
  the rebuilt tree matches the recomp-ui patch.
* Edge and focus ring looked at in captures: dark and light themes at 800x600,
  dark at 1920x1080.

Evidence: `local/prueba-tarjetas/capturas-visual/` (not in the repository; it holds
game pictures): before/after of the edge, and a clip where P2 goes from standing to
walking when its controller is connected (a virtual controller).

**Not checked:** a person on this build; physical controllers; the fallback (emblem
in the local version, label in this one) with the new geometry; other display scales; Linux. No independent review. Seen
and not changed: an opened list leaves an empty space above its first entry (the
30 Nov captures show it too).

### Local play: the pose follows the player selector (1 Dec 2026)

Maintainer's correction: the pose follows **Players** only. Every seat that plays
walks, even with its controller disconnected or nobody pressing anything; the seats
beyond that number stand, dimmed. The warning still says which player needs a
controller or the keyboard, and the green icon still shows input. This replaces the
poses by device of the section above; its other changes stand.

**Checked (clean build, scripted, hidden, saved controllers all disconnected, no
keyboard seat):** build; nine `fs_` tests; at 800x600 and 1920x1080, the selector
set to 2, 3, 4, 2, 4 and 3: exactly the first N cards walked, all in step, the rest
stood, also in a capture two launcher frames after each click. With a virtual
controller then connected and a button pressed: green icon on P1, warnings kept on
the seats without a device. Evidence:
`local/prueba-tarjetas/capturas-selector/` (not in the repository).

**Not checked:** a person on this build; physical controllers; the selector used by
keys or a pad (clicks only); unplugging a controller (the pose no longer reads the
devices); other display scales; Linux. No independent review.

### Preparing the game from the player's ROM, inside Sala (3 Dec 2026, option B prototype)

The package of option B holds **no game**: `Pedestal.exe` is the launcher without generated
code (`src/fs_launcher_only.cpp`: `launcher_only()` returns true and an empty dispatch table stands in
for the generated one), plus portable tools (`herramientas/`: `gba_recompile.exe`, a trimmed MinGW GCC,
`ninja`) and objects/libraries built in advance (`previo/`, with `previo/enlace.txt` naming what the
program links). The game, `FourSwordsRecomp.exe`, links the same objects plus `src/fs_full_build.cpp`
(`launcher_only()` false) and the generated code.

Flow: Home → Local play → Game files (the normal ROM picker) → once the ROM is accepted, **Prepare the
game** (`Section::Prepare` in `src/fs_sala.cpp`). `prepare::Job` (`src/fs_prepare.*`) runs on a thread:
check files and free space (1 GB) → translate (`gba_recompile`) → compile the generated files with `ninja`
(status lines `[k/N]` give "n of 34 files"; jobs = cores, one per 2.5 GB of RAM) → link into
`FourSwordsRecomp.exe.parcial` → rename, clean `generated/` and `obj/`, write **`preparado.txt` last**
(ROM SHA-1, build id, executable size). Each tool runs in its own Windows job object so Cancel ends
the whole tree; a retry keeps a finished translation (`generated/.listo`) and lets `ninja` resume. The
program is accepted as ready only if the marker exists, matches the ROM and this build, and the
executable has the recorded size **and the recorded digest** (`exe_hash`, a 64-bit hash of the whole file: it catches a damaged or replaced copy of the same size, not a deliberate forgery; reading 111 MB at each opening was not timed); a preparation that did not finish is meant never to leave a marker (the marker is deleted when a job starts; if it cannot be deleted the job fails). A marker that does not match makes the Prepare page say why ("damaged or replaced") and prepare again; deleting `preparado.txt` forces it. The saves
folder is never touched.

Hand-off: when the job ends the launcher asks for its normal PLAY, `main()` sees `Result::handoff`, starts
`FourSwordsRecomp.exe --open-local` and exits; `--open-local` opens Local play on the first frames in
which the remembered ROM is accepted (no second Home, no second ROM pick). Later openings of
`Pedestal.exe` check the marker before any window and start the game at once. While preparing, Back,
Esc and the tabs are ignored; only Cancel leaves (read from the code; not exercised in the tests).

One preparation per folder: a job holds `preparar.lock` (opened with no sharing, deleted when closed, so a
crash leaves nothing stale). A second `Pedestal.exe` in the same folder shows "A preparation is already running
in this folder" with *Check again* and does not touch the folder. Closing the window while preparing ends the
tools with it (job objects) and leaves the saves alone; the next opening shows Prepare and continues.

Online play is not reachable from `Pedestal.exe`: the Netplay card shows "Coming Soon" (`kOnlineOffered`,
`src/fs_modes.h`), the netplay views redirect to the Home page, the file screen's Online button is disabled,
and `main()` refuses any `--netplay-*` flag in the launcher-only program (exit code 2).

Paths with non-ASCII characters need the UTF-8 manifest of recomp-ui (`recomp-ui/windows/recomp_utf8.manifest`,
which CMake embeds). The package's own link line (`tools/package_pedestal.sh`, and the player's link through
`previo/enlace.txt`) had left it out: a folder such as "Prueba de Jesús" aborted at start with
`std::filesystem ... Illegal byte sequence`; the script now compiles it with `windres` into
`previo/obj/manifest.obj`, and `main()` finds its own folder with `GetModuleFileNameW` only.

The package is reproduced from the repository with `tools/package_pedestal.sh <build> <generated> <out>`
(texts and licences in `packaging/pedestal/`; the generated folder is only read to find which MinGW headers
the compiler needs, and nothing derived from the ROM enters the ZIP). The GCC/binutils/MinGW-w64 pieces come
unchanged from the MSYS2 packages; their licence texts are in `licenses/tools-msys2/`; **those licence texts
and the redistribution terms were not reviewed by a lawyer or re-checked** (see PROGRESS).

No console window (3 Dec 2026): `Pedestal.exe` and the game linked on the player's PC use the GUI subsystem
(`-mwindows` in `LIBS` of `tools/package_pedestal.sh`, hence also in `previo/enlace.txt`); the tools already ran with
`CREATE_NO_WINDOW`, and the hand-off starts a GUI program. Cause found in the previous package: a console-subsystem
`Pedestal.exe` opened a console window at double click (`conhost.exe` and a console window under it). Consequence: what
the programs print to stdout/stderr is seen only if the output is redirected; `preparar.log`, `fsr_local_last.log` and
Sala's own pages are not affected. The development build (CMake) keeps its console.

Verified 3 Dec 2026: see `PROGRESS.md` (same date), which lists what was and was not checked. Open: a person at the native dialog, a clean Windows,
slow PCs, disk-full and read-only folders. Authority: this is a prototype, not
published; the ZIP and its test folders live in `local/limpia/protoB/` (not in the repository).

### Distribution candidate of option B: what the ZIP holds, what is made afterwards, licences (3 Dec 2026)

Checked on the candidate built from the clean copy `local/limpia/c1/` (`build2` + `generated`) with
`tools/package_pedestal.sh`; the approved `def6` ZIP was left untouched as the reference.

**Is anything in the ZIP made from the ROM? Verified: no.**
- The ZIP holds no `generated/` folder, no `recompiled_*.cpp`, no `dispatch_table`, no symbol-map source and
  no `FourSwordsRecomp.exe`; `Pedestal.exe` links an empty dispatch table (`src/fs_launcher_only.cpp`).
- The objects and libraries in `previo/` are compiled from this repository's own sources and from GBARecomp's:
  `fs_boot`, `fs_save`, `fs_wide`, `fs_bios`, `main`, `fs_sysinfo`, `fs_full_build`, `fs_local`, `fs_pads`,
  `fs_prefs`, `fs_pause`, the libraries `libgbarecomp_*`, `libgame_launcher_ui`, `librecomp_*`, `libretcomm_rbengine`
  and the UTF-8 manifest. None reads the ROM at build time. `fs_bios` carries the MIT replacement BIOS
  (`third_party/cultofgba_bios`), not Nintendo's.
- Byte scan: 1,883 windows of 48 bytes taken from the ROM (windows of low variety discarded), searched in every file of a
  clean extraction of the ZIP: **0 hits**. The same scanner finds 381 of 381 windows when run on the ROM itself (so it
  does detect). **Limit:** it finds literal runs of ROM bytes, not text derived from them (disassembly, an address table
  built from the ROM); that case is excluded by reading the package list above, not by the scan.
- Metadata that does ship: `datos/game.toml` and `datos/symbols/*` (names and addresses of the game, the
  translator's input; they hold no ROM bytes). They describe the game's structure, and whether that is acceptable to
  publish is **not decided** (PROGRESS).

**What is only produced after the player chooses their file** (`prepare::Job`, in the program's own folder): `rom.cfg`
(the ROM's path), `generated/` (translated C++, 34 files; deleted when the build ends), `obj/` (deleted),
`FourSwordsRecomp.exe` (generated code compiled in), `preparado.txt`, `preparar.lock` (while running),
`preparar.log`/`preparar-*.log`, and later the saves (`saves/`), settings and session logs. The ROM itself is read in
place and never copied.

**Tools shipped, with the exact packages.** `tools/msys2_inventory.sh` asks pacman which package owns each shipped
file (`pacman -Qo`) and writes `licenses/TOOLS-PACKAGES.txt` (package, version, licence as recorded, `pacman -Qkk`
integrity, files shipped, source package). Result: 19 MSYS2 packages (`mingw-w64-x86_64-`: SDL2 2.32.10-1, binutils 2.47-3,
crt and headers and winpthreads/libwinpthread 14.0.0.r426.g4564ee4b5-1, gcc/libgcc/libstdc++ 16.2.0-4, gettext-runtime 1.0-1,
gmp 6.3.0-2, isl 0.28-1, libiconv 1.19-1, mpc 1.4.1-1, mpfr 4.2.2-3, ninja 1.13.2-1, windows-default-manifest 20260815-1,
zlib 1.3.2-2, zstd 1.5.7-2); every one reports 0 altered files, so the shipped files are the package's own. Sources:
16 MSYS2 source packages (`https://repo.msys2.org/mingw/sources/`; PKGBUILD, patches and the upstream tarball) are fetched and
checked against their signatures with `tools/fetch_msys2_sources.sh`; they are published **next to** the ZIP
(`fuentes-correspondientes/`, with `SHA256SUMS.txt` and `SIGNATURES.txt`), not inside it. `SOURCE-OFFER.txt` (in the ZIP)
says where they are and carries a three-year written offer.
Licence texts: only the shipped packages' folders are copied from MSYS2 (`licenses/tools-msys2/`; before, the whole
MSYS2 licence folder, 55 folders, went in). MSYS2 ships no text for GMP, MPFR, MPC and ISL: they were taken from the
upstream tarballs (`packaging/pedestal/licenses/tools-extra/`, with a README that says which file comes from where).
`windows-default-manifest` is recorded as `custom:Public Domain` and has no text to ship.
**Not verified:** that MSYS2's licence field is complete for each package (it is MSYS2's own record, not an audit of
every file); that the written offer wording is enough; any legal review. The publisher's contact and the repository
address in `SOURCE-OFFER.txt` are placeholders to fill before publishing.

**Pictures.** The launcher tolerates a missing image (id 0 draws nothing). `brand_mark`, `pad_gba` and `verdict_ok/warn/
bad/none` (.tga) were removed from the candidate: in a pixel comparison of the Pedestal pages (static pages, rom.cfg
present or not, with and without the six files) **0 pixels differ**; Sala draws its own logo. In the candidate itself (first use
to the hand-off, 116 s; second opening; the game's Play, Game files and Settings pages looked at, Controls and Mods pages
captured but not inspected) nothing is visibly missing. Not compared pixel by pixel against `def6` in the full game. `flags.png` stays (it is used).
The original photograph of `pad_gba` was identified and matches (PROGRESS), but it is no longer needed by the package.

#### Closing the candidate (`cand2`, 4 Dec 2026)

**Game metadata (`datos/game.toml`, `datos/symbols/*`).** Where they come from, in this repository's history:
`game.toml` (269 lines) is hand-written and grew with the milestones (first commit 22 Oct 2026, "scaffold on GBARecomp"):
identity hashes, save type, hand-declared jump tables, code copies and entry points found while running the game (each
address "verified against the player's dump", as its header says). Its names are this project's own labels plus the
community-standard names of the GBA sound driver (`m4aSoundMain`, `SoundMain`, `MPlayMain`, `SoundMainRAM`); no record of any decompilation
source was copied as far as the history shows (not audited line by line; CLAUDE.md allows importing names and addresses only; no `imported_symbols.tsv` exists, the translator
reports "loaded 0 seed symbols"). `AZLE_symbols.toml` (420 lines, 52 notes) is written by `tools/audit_jump_tables.py` from
the translator's own report; `AZLE_data_pointers.toml` (5,428 lines, about 1,350 entries) by `tools/scan_code_pointers.ps1`
scanning the ROM for Thumb pointers. Both hold **addresses and modes only, no ROM bytes** (the byte scan agrees). **What
`gba_recompile` is given:** the package passes all three files (`src/fs_prepare.cpp`), and they are the configuration with
which the game was prepared and tested. The translator also produces output with partial configurations, but a different
one. Measured on the real ROM with the package's own translator: `game.toml` alone discovers 486,689 functions (data decoded as ARM code), writes
605 MB of C++ and reached 7 GB of RAM; with `AZLE_symbols.toml` 33,971 functions (329 MB); with both 47,198 (447 MB), the
configuration the game is built from (the partial ones were not played). **Decision (maintainer, 4 Dec 2026):** the three
files stay in the candidate. They describe the structure of Nintendo's game; no legal view is given here. The ROM-derived
part is the list of addresses found by scanning; the rest is the project's own work.

**Binary to source packages.** The 19 binary packages come from 16 source packages (gcc builds `gcc`, `libgcc` and
`libstdc++`; winpthreads builds `winpthreads` and `libwinpthread`; gettext builds `gettext-runtime`): table in
`packaging/pedestal/SOURCES-README.txt`. Opening every archive (read through `.SRCINFO`): all 75 files each recipe lists
are inside (PKGBUILD, patches, upstream tarballs and signatures); for `crt`, `headers` and `winpthreads` the recipe fetches
a git commit and the package holds the whole repository (the named commit `4564ee4b5` was found in it); `windows-default-
manifest` holds its generator `genrc.py`. Nothing is missing that the recipes download; the PKGBUILD URLs are only where the
files came from. **Not verified:** that the upstream tarballs match the checksums in each PKGBUILD (the signatures of the
source packages were verified, not each inner hash), and that the recipes rebuild the binaries bit for bit (not tried).
`tools/package_sources.sh` builds `Pedestal-fuentes-win64.zip` (all 16 source packages and signatures, `SHA256SUMS.txt`,
`SIGNATURES.txt`, `SOURCES-README.txt`, the inventory; 328 MB), checks that the folder holds exactly the packages the
inventory names, and round-trips the checksums after extraction.

**Publishing mode.** ZIP and sources archive side by side in the same release; `SOURCE-OFFER.txt` points to the sources
archive and to MSYS2, and to the public repository (https://github.com/Jyhsus/FourSwordsRecomp, answers HTTP 200 without
login, 4 Dec 2026; it may not yet hold the commit of this build) and its issues page; no personal contact is written
anywhere. Decision (maintainer, 4 Dec 2026): option A, both ZIPs together in the same release with their hashes and the download
instructions; the three-year written offer is **not in the ZIP** (draft kept in `packaging/pedestal/WRITTEN-OFFER-DRAFT.md`).
Push and publication still await the maintainer's authorisation. External texts: `packaging/pedestal/DOWNLOAD.md` / `DESCARGA.es.md` (with both SHA-256).

**Last test (`cand2`, final ZIP).** Clean extraction; first use to the hand-off 112.5 s; second opening; a two-player local
session with two guests from the prepared game: both players in mode 9 (the link room) through frame 1,200, 0 stalls in
the first 600 frames (dummy audio, no controller, keyboard for player 1). Controls page viewed (keyboard layout, assignment
list); Mods shows the "Mods in development" notice (as designed). An earlier capture of Controls was wrong (the Mods
notice was covering it) and was repeated. Not repeated on `cand2`: two instances, damaged executable, cancel, a clean PC.
