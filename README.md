# FourSwordsRecomp — Pedestal

**Play *The Legend of Zelda: Four Swords* on your PC, with 2 to 4 players on the same computer — a native recompilation of the GBA game, on its own, without *A Link to the Past*.**

*🇪🇸 Leer en español: [README.es.md](README.es.md)*

<p align="center">

### ⬇️ [Download Pedestal for Windows — v0.0.1-alpha](https://github.com/Jyhsus/FourSwordsRecomp/releases/tag/v0.0.1-alpha)

[`Pedestal-win64.zip`](https://github.com/Jyhsus/FourSwordsRecomp/releases/download/v0.0.1-alpha/Pedestal-win64.zip) · 40.3 MiB · Windows 64-bit · pre-release

</p>

> ⚠️ **Alpha.** Local multiplayer works; everything else is closed or planned (see the table below).
> You need **your own ROM** of the US cartridge: it is not included and never will be.
> The program is not code-signed, so Windows may warn you. It has not been tested on a clean PC
> without development tools, nor with every antivirus, nor with several controllers handled by a
> person (see [PROGRESS.md](PROGRESS.md)). Expect rough edges.

> **Built on [GBARecomp](https://github.com/mstan/gbarecomp) by Matthew Stan.**
> This project would not exist without it: GBARecomp provides the ARM7TDMI
> recompiler, the modeled GBA hardware, the launcher, link-cable netplay and the
> self-healing runtime. If you like this project, please ⭐ star and support
> [GBARecomp](https://github.com/mstan/gbarecomp) and its other game ports, and
> report framework bugs upstream.

---

## What can you do today?

| Mode | Status | What it means in this alpha |
|---|---|---|
| **Local play** (2–4 players, one PC) | ✅ **Available** | Split screen, one save file per player or Guest, keyboard and controllers, a pause menu with game volume. The keyboard belongs to one player; every other player needs a controller. |
| **Single player** (Anniversary style) | 📋 Planned — "Coming Soon" | Two virtual GBAs, you control one Link and the other follows. Closed in the launcher. |
| **Netplay** (online, 2–4 players) | 🔧 Not available — "Coming Soon" | The engine's netcode exists but the game has not been tested online; closed in the launcher. Progress made online would not be saved yet ([docs/DESIGN.md](docs/DESIGN.md) §10). |
| **Mods** | 🚧 In development | The page only shows a notice. |

## First start, with your own ROM (Windows)

1. Download [`Pedestal-win64.zip`](https://github.com/Jyhsus/FourSwordsRecomp/releases/download/v0.0.1-alpha/Pedestal-win64.zip)
   (SHA-256 `81958eaab6df0429f1009d15a340cc37cc93213bccdc36648f713517e969900e`) and extract **all of it** into an empty folder where you can write (not "Program Files").
2. Open **`Pedestal.exe`**.
3. Go to **Local play** and press "Choose ROM…": pick your **US ROM of *The Legend of Zelda: A Link to the Past & Four Swords*** (code `AZLE`, an unzipped `.gba`, SHA-1 `a272055abbbf6c26b0cd54c87395d01699589161`; details in [baserom.md](baserom.md)). Your ROM is read in place, never copied or changed.
4. Press "Prepare the game". **This happens only once:** the game is made on your PC from your ROM. Initial setup took about two minutes on our test PC; the time depends on your PC. It needs 1 GB free while it runs and about 200 MB stay afterwards. When it ends the game opens on "Local play"; later starts are immediate.
5. Choose 2 to 4 players, each player's save file (or Guest) and controller, and press "Start".

No GBA BIOS file is needed: a freely licensed replacement is built into the program. The ZIP's `READ-ME-FIRST.txt` explains where your saves are kept and how to back them up.

The ZIP contains **no game**: no ROM, no Nintendo BIOS, no code generated from the game, no pictures or sound from it. It does carry free tools from MSYS2 (GCC, binutils, MinGW-w64 and libraries) that make the game on your PC; their licences are in `licenses/` and the source is in the release's second file, [`Pedestal-fuentes-win64.zip`](https://github.com/Jyhsus/FourSwordsRecomp/releases/download/v0.0.1-alpha/Pedestal-fuentes-win64.zip) (327.8 MiB, SHA-256 `e52ede86175a6bb6fb4b99f638796859c2768d5eff6d6c16f8e826260f1ab4b1`; not needed to play). `SOURCE-OFFER.txt` explains it.

## Guides and documents

| Need | Read |
|---|---|
| How a person tests the alpha, step by step | [docs/PLAYTEST.md](docs/PLAYTEST.md) ([Español](docs/PLAYTEST.es.md)) |
| Design, goals, evidence and the packaging of the alpha | [docs/DESIGN.md](docs/DESIGN.md) ([Español](docs/DESIGN.es.md)) |
| Milestones, pending work and what is not verified | [PROGRESS.md](PROGRESS.md) ([Español](PROGRESS.es.md)) |
| The expected ROM | [baserom.md](baserom.md) |
| Local engine patches and their upstream status | [patches/README.md](patches/README.md) ([Español](patches/README.es.md)) |

---

## What is this?

In 2002, *Four Swords* shipped on the same Game Boy Advance cartridge as
*A Link to the Past*. It needed 2–4 players, each with their own GBA, cartridge
and a link cable. In 2011 Nintendo released the *Anniversary Edition* for
DSi/3DS, which added single-player mode and new stages, but it was only
available for free for a limited time.

FourSwordsRecomp aims to make the original GBA game playable natively on PC:

| Goal | How | Status |
|---|---|---|
| **Four Swords only** | Boot straight into Four Swords; *A Link to the Past* is never started | ✅ |
| **Local multiplayer, 2–4 players** | Several virtual GBAs in one process joined by the emulated cable; split screen | ✅ alpha |
| **Single player, Anniversary style** | Two virtual GBAs run locally; you control one Link, the other follows; swap with L/R | 📋 planned |
| **Online multiplayer, 2–4 players** | Every PC runs all virtual GBAs; only controller inputs travel over the network (delay or rollback netcode) | 🔧 framework ready, game untested |
| **Anniversary Edition content** | Research only: the DSi version is different code; possibly convert stage *data* from the player's own dump | 🔬 may be impossible |
| **Launcher** | GBARecomp's launcher, redesigned: one window with Home, settings (dark or light, English or Spanish), 4 save files to create, rename and erase (the cartridge's 3, which one player can also play, and a 4th kept in `<save>.file4.sav` for local play), controls, and the Local page with a card per player. The alpha closes single player, netplay and Mods | ✅ local play; the rest closed |
| **16:9 view** | An optional widescreen view | 🔬 experimental, with known limits ([docs/DESIGN.md](docs/DESIGN.md) §11) |

The detailed reasoning for each goal is in **[docs/DESIGN.md](docs/DESIGN.md)**.

### What "static recompilation" means

The game's ARM machine code is translated **ahead of time** into C++ and
compiled into a normal executable. The game logic runs as native code instead
of being emulated instruction by instruction. The hardware around it (graphics,
sound, timers, save chip, link port) is modeled by GBARecomp's runtime. That
opens the door to things an emulator can't easily do, such as hooking the
game's own functions to add a single-player mode.

## What you need

* Your **own dump** of *The Legend of Zelda: A Link to the Past & Four Swords*
  (**USA**, `AZLE`). SHA-1 and details in [baserom.md](baserom.md).

No GBA BIOS is needed: a freely licensed replacement,
[Cult-of-GBA/BIOS](https://github.com/Cult-of-GBA/BIOS) (MIT, DenSinH and
fleroviux; [third_party/cultofgba_bios](third_party/cultofgba_bios/PROVENANCE.md)),
is built into the program. It is not Nintendo's, and its accuracy limits are
recorded in [docs/DESIGN.md](docs/DESIGN.md) section 8.2.

**No ROM, Nintendo BIOS, generated code or game assets are included or will ever be
distributed.** The generated C++ is derived from the ROM, so it is produced on
your machine and is git-ignored. In the Windows download of the alpha ("option B", Pedestal)
the game itself is not in the ZIP: it is made on your PC, from your own ROM, after you choose
that file (checked 3–4 Dec 2026: no ROM bytes found in the ZIP, no generated code or game
executable in it; [docs/DESIGN.md](docs/DESIGN.md), end of the document). The ZIP does carry
free tools from MSYS2 (GCC, binutils, MinGW-w64 and their libraries): their licences,
exact packages and where to get the source are in `licenses/` and `SOURCE-OFFER.txt`.
The game made on your PC does contain code compiled from your ROM; how that should be
described is still an open question recorded in [PROGRESS.md](PROGRESS.md) ("Distributing the alpha").

## Building from source (Windows)

Only needed if you want to build the game yourself instead of using the download above.

As in GBARecomp's own Windows guide, the recompiler is built with Visual
Studio's MSVC and the playable game with MSYS2 MinGW-w64.

Requirements: Git, Visual Studio 2022 or 2026 (Build Tools are enough) with
*Desktop development with C++*, CMake, and [MSYS2](https://www.msys2.org/) with
the MinGW64 toolchain and SDL2:

```sh
# in the MSYS2 MINGW64 shell
pacman -S --needed mingw-w64-x86_64-toolchain mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja mingw-w64-x86_64-SDL2
```

```powershell
git clone --recurse-submodules https://github.com/Jyhsus/FourSwordsRecomp.git
cd FourSwordsRecomp
# Local engine patches, in this order; CMake stops if one is missing
# (see patches/README.md)
git -C gbarecomp apply ../patches/gbarecomp/0001-runtime-request-quit.patch
git -C gbarecomp apply ../patches/gbarecomp/0002-link-hub-transfer-time-override.patch
git -C gbarecomp apply ../patches/gbarecomp/0003-host-window-gamepad-switch.patch
git -C gbarecomp apply ../patches/gbarecomp/0005-ppu-wide-candidate-init.patch
git -C gbarecomp apply ../patches/gbarecomp/0006-ppu-wide-bg-tile-rows.patch
git -C gbarecomp apply ../patches/gbarecomp/0007-host-window-host-ui.patch
git -C gbarecomp apply ../patches/gbarecomp/0008-runtime-builtin-bios.patch
# Local launcher patches
git -C recomp-ui apply ../patches/recomp-ui/0001-launcher-host-ui.patch
git -C recomp-ui apply ../patches/recomp-ui/0002-launcher-gl-init-check.patch

# 1. Build the recompiler (MSVC; use "Visual Studio 17 2022" for VS 2022)
cmake -S gbarecomp -B gbarecomp\build -G "Visual Studio 18 2026" -A x64
cmake --build gbarecomp\build --config Release --target gba_recompile

# 2. Put your files in place (never committed)
mkdir roms
copy "D:\path\to\your\AZLE.gba" roms\zelda_lttp_four_swords_usa.gba

# 3. Recompile the replacement BIOS once, then generate C++ from your ROM (~2 min)
powershell -ExecutionPolicy Bypass -File tools\regen_bios.ps1
powershell -ExecutionPolicy Bypass -File tools\regen.ps1

# 4. Build the game (MinGW64 + SDL2, windowed with the launcher)
$env:PATH = "C:\msys64\mingw64\bin;$env:PATH"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target FourSwordsRecomp

# 5. Run (C:\msys64\mingw64\bin must be on PATH for SDL2.dll and the C++ runtime)
.\build\FourSwordsRecomp.exe
```

For comparisons only, `-DFSR_FREE_BIOS=OFF` builds with your own retail BIOS
(`gbarecomp\bios\gba_bios.bin`, SHA-1
`300c20df6731a33952ded8c436f7f186d25d3492`), recompiled with
`cd gbarecomp; .\build\Release\gba_recompile.exe --bios bios\gba_bios.bin --config bios\gba_bios.toml`.
That step modifies a tracked placeholder inside the `gbarecomp` submodule
(`src/runtime/generated_bios/`). The file is derived from your BIOS: never
commit it, and never distribute that executable.

On Linux/macOS apply the same patches, then use `tools/regen_bios.sh`,
`tools/regen.sh` and a normal CMake build. The GBARecomp
[getting-started guide](https://github.com/mstan/gbarecomp/blob/main/docs/GETTING_STARTED.md)
covers toolchain problems. The alpha itself is Windows-only; a Linux build has not been tried.

## Milestones

Details, pending work and what has not been verified: [PROGRESS.md](PROGRESS.md).

| Milestone | Status |
|---|---|
| ROM, BIOS and save type identified; `game.toml` written | ✅ |
| M1 — native build boots through the BIOS and the Nintendo/Capcom logos to the file-select screen | ✅ (headless Linux, 22 Oct 2026) |
| M2 — direct boot into Four Swords: picking a save file skips "CHOOSE A GAME" and starts the Four Swords intro (`FSR_STOCK_MENU=1` restores the stock screen) | ✅ (Windows, 22 Oct 2026; the one-GBA lobby stays stable for 40,000 frames; launcher toggle pending) |
| M3 — two consoles linked locally through the emulated cable | ✅ in one process; the netplay path (two processes) is pending |
| Local multiplayer, 2–4 players | ✅ alpha, published as v0.0.1-alpha |
| M4 — Anniversary-style single player | 📋 |
| M5 — online 2 players, then 3–4 | 📋 |
| M6 — Anniversary content research (go / no-go) | 🔬 may be impossible |

How many functions the translation produces is recorded with differing figures in
[PROGRESS.md](PROGRESS.md) ("Discrepancies kept"); the count of 1,537 that this page used to
show is one of them and is no longer stated here.

## Repository layout

| Path | Contents |
|---|---|
| `gbarecomp/` | GBARecomp framework (git submodule) |
| `recomp-ui/` | Shared launcher UI (git submodule) |
| `game.toml` | Recompiler and runtime configuration for `AZLE` |
| `src/` | Game-owned code: entry point, Four Swords hooks, the launcher pages, local multiplayer |
| `tools/` | `regen.ps1` / `regen.sh` — regenerate C++ from your ROM; `package_pedestal.sh` — assembles the download |
| `packaging/` | Texts that ship with the download (read-me files, source offer, download page) |
| `patches/` | Local GBARecomp and launcher patches waiting for upstream (see its README) |
| `tests/` | Host-side tests (`ctest --test-dir build -R "^fs_"`: saves, split-screen layout, local settings, controllers) and input scripts for 2-4 linked GBAs |
| `symbols/` | Function/data names discovered during reverse engineering |
| `generated/` | Local generated C++ (git-ignored) |
| `docs/` | Design, roadmap, research notes, the playtest guide ([PLAYTEST.md](docs/PLAYTEST.md)) (English + Spanish) |

## Contributing

Help is very welcome, especially with reverse engineering (finding the game-select
routine, player object structures in RAM, the link protocol) and testing.
Engine problems belong in [GBARecomp's issue tracker](https://github.com/mstan/gbarecomp/issues);
Four Swords–specific problems belong here.

## Credits

* **[GBARecomp](https://github.com/mstan/gbarecomp)** — Matthew Stan and contributors: recompiler, runtime, launcher ([recomp-ui](https://github.com/mstan/recomp-ui)) and netplay.
* **[zeldaret/tmc](https://github.com/zeldaret/tmc)** — *The Minish Cap* decompilation, a reference for the shared Capcom/Flagship engine.
* **[recomp-net](https://github.com/RetroPortingToolKit/recomp-net)** and **[rbengine](https://github.com/RetroPortingToolKit/rbengine)** — networking and rollback used by GBARecomp.
* **[Cult-of-GBA/BIOS](https://github.com/Cult-of-GBA/BIOS)** — the freely licensed replacement BIOS built into the program.

## License

[PolyForm Noncommercial 1.0.0](LICENSE), the same license as GBARecomp, which
this project builds on. Non-commercial use only.

*The Legend of Zelda*, *Four Swords* and *A Link to the Past* are trademarks of
Nintendo. This project is not affiliated with or endorsed by Nintendo or by
the GBARecomp authors.
