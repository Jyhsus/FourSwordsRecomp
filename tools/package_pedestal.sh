#!/usr/bin/env bash
# package_pedestal.sh - assembles the "option B" package: Pedestal.exe (the launcher without the game)
# plus the tools that make the game on the player's own PC from the player's own ROM
# (docs/DESIGN.md, "Preparing the game from the player's ROM, inside Sala").
#
#   tools/package_pedestal.sh <build-dir> <generated-dir> <out-dir>
#
#   build-dir      a CMake build of this repository (FSR_FREE_BIOS=ON) with FourSwordsRecomp already built:
#                  its objects and libraries are packed in advance (previo/). Nothing in it depends on a ROM.
#   generated-dir  the local generated/ folder of that build. It is only READ to learn which MinGW headers the
#                  compiler needs; none of it (derived from the ROM) goes into the package.
#   out-dir        receives Pedestal/ and Pedestal-win64.zip (replaced if they exist).
#
# Needs MSYS2 MinGW64 (MSYS2_ROOT, default /c/msys64) and Windows' tar (bsdtar) for the ZIP; run it from an
# MSYS2/Git bash. The ROM, the BIOS file, generated code and saves never enter the package.
set -euo pipefail

BUILD=${1:?build dir}
GENERATED=${2:?generated dir}
OUT=${3:?output dir}
HERE=$(cd "$(dirname "$0")/.." && pwd)
M=${MSYS2_ROOT:-/c/msys64}/mingw64
export PATH="$M/bin:$PATH"
D=$OUT/Pedestal
TOOLS=$D/herramientas/mingw64
GCCLIB=lib/gcc/x86_64-w64-mingw32/$(g++ -dumpversion)

BUILD=$(cd "$BUILD" && pwd)
GENERATED=$(cd "$GENERATED" && pwd)
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
D=$OUT/Pedestal
TOOLS=$D/herramientas/mingw64
rm -rf "$D" "$OUT/Pedestal-win64.zip"
mkdir -p "$D/previo/obj" "$D/previo/lib" "$D/datos/symbols" "$D/herramientas" "$TOOLS/bin" "$D/licenses" "$D/docs" \
         "$D/previo/gbarecomp/src/armv4t" "$D/previo/gbarecomp/external/arm-recomp-core/profiles/armv4t_gba"

# ---- 1. objects and libraries of the build (nothing here comes from the ROM) ----
for o in fs_boot fs_save fs_wide fs_bios; do
    cp "$BUILD/CMakeFiles/fsr_game.dir/src/$o.cpp.obj" "$D/previo/obj/$o.obj"
done
for o in main fs_sysinfo fs_full_build fs_local fs_pads fs_prefs fs_pause; do
    cp "$BUILD/CMakeFiles/FourSwordsRecomp.dir/src/$o.cpp.obj" "$D/previo/obj/$o.obj"
done
for l in runtime debug gba armv4t netplay recompile_core heal_gate; do
    cp "$BUILD/gbarecomp_build/libgbarecomp_$l.a" "$D/previo/lib/"
done
cp "$BUILD/libgame_launcher_ui.a" "$BUILD/librecomp_launcher_netplay.a" "$D/previo/lib/"
cp "$BUILD/gbarecomp_build/external/rbengine/libretcomm_rbengine.a" \
   "$BUILD/gbarecomp_build/external/recomp-net/librecomp_net.a" "$D/previo/lib/"
cp "$M/lib/libSDL2.dll.a" "$D/previo/lib/"
# the headers the generated files include
cp "$HERE"/gbarecomp/src/armv4t/runtime_arm.h "$HERE"/gbarecomp/src/armv4t/runtime_arm_types.h \
   "$HERE"/gbarecomp/src/armv4t/runtime_wait_inline.h "$HERE"/gbarecomp/src/armv4t/runtime_wait_model.h \
   "$D/previo/gbarecomp/src/armv4t/"
cp "$HERE"/gbarecomp/external/arm-recomp-core/profiles/armv4t_gba/runtime_arm_types.h \
   "$D/previo/gbarecomp/external/arm-recomp-core/profiles/armv4t_gba/"

# ---- 2. what the ROM translator reads (names and addresses of the game; no ROM data) ----
cp "$HERE/game.toml" "$D/datos/"
cp "$HERE"/symbols/*.toml "$D/datos/symbols/"
cp "$HERE"/symbols/*.tsv "$D/datos/symbols/" 2>/dev/null || true

# ---- 3. the tools: gba_recompile, ninja, a trimmed GCC ----
cp "$BUILD/gbarecomp_build/gba_recompile.exe" "$D/herramientas/"
cp "$M/bin/ninja.exe" "$M/bin/g++.exe" "$M/bin/as.exe" "$M/bin/ld.exe" "$TOOLS/bin/"
mkdir -p "$TOOLS/$GCCLIB" "$TOOLS/x86_64-w64-mingw32/lib" "$TOOLS/lib"
for f in cc1plus.exe collect2.exe liblto_plugin.dll lto-wrapper.exe crtbegin.o crtend.o libgcc.a libgcc_eh.a; do
    cp "$M/$GCCLIB/$f" "$TOOLS/$GCCLIB/"
done
# MinGW headers: exactly the ones g++ lists for each kind of generated file
INC="-I$HERE/gbarecomp/src/armv4t -I$HERE/gbarecomp/external/arm-recomp-core/profiles/armv4t_gba"
DEFS="-DGBARECOMP_ENABLE_MODS=1 -DGBARECOMP_HAVE_BIOS_RECOMP=1 -DGBARECOMP_HAVE_SDL2 -DGBARECOMP_RUNTIME_UI=1"
FIRST=$(ls "$GENERATED"/recompiled_*.cpp | head -1)
MW=$(cygpath -m "$M")   # how g++ prints the MinGW folder (C:/msys64/mingw64)
HEADERS=$OUT/headers.txt
: > "$HEADERS"
for f in "$GENERATED"/dispatch_table.cpp "$FIRST" "$GENERATED"/symbol_map*.cpp; do
    [ -f "$f" ] || continue
    g++ -M $DEFS $INC -std=gnu++20 "$f" > "$HEADERS.dep" || { echo "package: g++ -M failed on $f" >&2; exit 1; }
    tr ' ' '\n' < "$HEADERS.dep" | tr -d '\\\r' | grep "^$MW/" | sed "s#^$MW/##" | sort -u >> "$HEADERS" || true
    rm -f "$HEADERS.dep"
done
sort -u "$HEADERS" -o "$HEADERS"
while IFS= read -r rel; do
    [ -f "$M/$rel" ] || { echo "package: header $rel named by the compiler is missing" >&2; exit 1; }
    mkdir -p "$TOOLS/$(dirname "$rel")"
    cp "$M/$rel" "$TOOLS/$rel"
done < "$HEADERS"
rm -f "$HEADERS"
# start files and libraries the link needs
for f in crt2.o default-manifest.o libmingw32.a libmingwex.a libmoldname.a libmsvcrt.a libgcc_s.a libpthread.dll.a \
         libstdc++.dll.a libkernel32.a libuser32.a libgdi32.a libwinspool.a libshell32.a libole32.a liboleaut32.a \
         libuuid.a libcomdlg32.a libadvapi32.a libwinmm.a libopengl32.a libd2d1.a libdwrite.a libwindowscodecs.a \
         libws2_32.a libiphlpapi.a libbcrypt.a; do
    cp "$M/lib/$f" "$TOOLS/lib/"
done
# the DLLs the tools import (closure over objdump)
DLLS=""
closure() {
    local d
    for d in $(objdump -p "$1" | awk '/DLL Name/{print $3}'); do
        if [ -f "$M/bin/$d" ] && [[ " $DLLS " != *" $d "* ]]; then
            DLLS="$DLLS $d"
            closure "$M/bin/$d"
        fi
    done
}
for exe in "$TOOLS/bin/g++.exe" "$TOOLS/bin/as.exe" "$TOOLS/bin/ld.exe" "$TOOLS/bin/ninja.exe" \
           "$TOOLS/$GCCLIB/cc1plus.exe" "$TOOLS/$GCCLIB/collect2.exe" "$D/herramientas/gba_recompile.exe"; do
    closure "$exe"
done
for d in $DLLS; do cp "$M/bin/$d" "$TOOLS/bin/"; done

# ---- 4. what the linking needs: previo/enlace.txt, Pedestal.exe ----
# -mwindows (GUI subsystem) is in LIBS on purpose: a console-subsystem program opens a console window when it is
# double-clicked, and the game linked on the player's PC from the same line would open another one at the hand-off.
# Sala is then the only window. Messages written to stdout/stderr are only seen when the output is redirected
# (the logs next to the program, preparar.log and fsr_local_last.log, are not affected).
L=previo/lib/
LIBS="-mwindows -Wl,--start-group ${L}libgbarecomp_runtime.a ${L}libgbarecomp_debug.a ${L}libgbarecomp_gba.a ${L}libgbarecomp_armv4t.a -Wl,--end-group ${L}libgbarecomp_netplay.a ${L}libgame_launcher_ui.a ${L}libgbarecomp_netplay.a ${L}libgbarecomp_runtime.a ${L}libgbarecomp_debug.a ${L}libgbarecomp_recompile_core.a ${L}libgbarecomp_heal_gate.a ${L}libgbarecomp_gba.a ${L}libgbarecomp_armv4t.a ${L}libSDL2.dll.a -lcomdlg32 -luser32 -lwinmm ${L}libretcomm_rbengine.a -lopengl32 -ld2d1 -ldwrite -lwindowscodecs -lole32 -lopengl32 -ld2d1 -ldwrite -lwindowscodecs -lole32 ${L}librecomp_launcher_netplay.a ${L}librecomp_net.a -lws2_32 -liphlpapi -lbcrypt -lshell32 ${L}libSDL2.dll.a -lkernel32 -luser32 -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 -luuid -lcomdlg32 -ladvapi32"
HEAD="fs_boot fs_save fs_wide fs_bios"
TAIL="main fs_sysinfo fs_local fs_pads fs_prefs fs_pause fs_full_build manifest"
printf 'head=%s\ntail=%s\nlibs=%s\n' "$HEAD" "$TAIL" "$LIBS" > "$D/previo/enlace.txt"
# Pedestal.exe: the same objects without the generated code and without fs_full_build, with the
# launcher-only marker and an empty dispatch table (src/fs_launcher_only.cpp)
cd "$D"
# The UTF-8 manifest recomp-ui gives every launcher executable (recomp-ui/windows/recomp_utf8.manifest).
# CMake links it in; this manual link must too, or a folder such as "Prueba de Jesús" aborts at start
# (std::filesystem: "Illegal byte sequence"). windres turns it into an object the player's link reuses.
printf '1 24 "%s"\n' "$(cygpath -m "$HERE")/recomp-ui/windows/recomp_utf8.manifest" > previo/manifest.rc
windres -O coff previo/manifest.rc previo/obj/manifest.obj
rm -f previo/manifest.rc
# An icon (resource 1, which SDL's window class loads: Explorer, title bar, taskbar), only if the project has one
# (assets/brand/pedestal.ico, made by tools/brand_render.py from its own logo). The player's link reuses this object, so
# the game made on the player's PC has it too. Without the file the package is built as before.
ICONO=""
if [ -f "$HERE/assets/brand/pedestal.ico" ]; then
    printf '1 ICON "%s"\n' "$(cygpath -m "$HERE")/assets/brand/pedestal.ico" > previo/icono.rc
    windres -O coff previo/icono.rc previo/obj/icono.obj
    rm -f previo/icono.rc
    ICONO=" icono"
    printf 'head=%s\ntail=%s\nlibs=%s\n' "$HEAD" "$TAIL$ICONO" "$LIBS" > "$D/previo/enlace.txt"
fi
g++ -O3 -DNDEBUG -std=gnu++20 -I"$HERE/src" -c "$HERE/src/fs_launcher_only.cpp" -o previo/obj/fs_launcher_only.obj
OBJS=""
for o in $HEAD; do OBJS="$OBJS previo/obj/$o.obj"; done
OBJS="$OBJS previo/obj/fs_launcher_only.obj"
for o in main fs_sysinfo fs_local fs_pads fs_prefs fs_pause manifest${ICONO}; do OBJS="$OBJS previo/obj/$o.obj"; done
# shellcheck disable=SC2086
g++ -O3 -DNDEBUG -Wl,--stack,16777216 -o Pedestal.exe $OBJS $LIBS
rm -f previo/obj/fs_launcher_only.obj

# ---- 5. the program's own files, licences, documents, texts ----
for d in SDL2 libgcc_s_seh-1 libstdc++-6 libwinpthread-1; do cp "$M/bin/$d.dll" "$D/"; done
cp -r "$BUILD/assets" "$D/assets"
# Six images are not used by any page of the launcher (tested: pixel-identical pages with and without them) and
# their provenance is not settled; they stay out of the package (docs/DESIGN.md, option B).
for t in brand_mark pad_gba verdict_ok verdict_warn verdict_bad verdict_none; do
    f=$(find "$D/assets" -type f -name "$t.tga" | head -1)
    [ -n "$f" ] && rm -f "$f"
done
LIC=$D/licenses
P=$HERE/packaging/pedestal
cp "$HERE/LICENSE" "$LIC/FourSwordsRecomp-PolyForm-Noncommercial-1.0.0.txt"
cp "$HERE/gbarecomp/LICENSE" "$LIC/gbarecomp-PolyForm-Noncommercial-1.0.0.txt"
cp "$HERE/recomp-ui/LICENSE" "$LIC/recomp-ui-MIT.txt"
cp "$HERE/gbarecomp/external/arm-recomp-core/LICENSE" "$LIC/arm-recomp-core-MIT.txt"
cp "$HERE/gbarecomp/external/rbengine/LICENSE" "$LIC/rbengine-MIT.txt"
cp "$HERE/gbarecomp/external/recomp-net/LICENSE" "$LIC/recomp-net-MIT.txt"
cp "$HERE/recomp-ui/src/third_party/imgui/LICENSE.txt" "$LIC/dear-imgui-MIT.txt"
cp "$BUILD/licenses/cultofgba_bios.txt" "$LIC/replacement-BIOS-cultofgba-MIT.txt"
cp "$HERE/third_party/cultofgba_bios/LICENSE" "$LIC/replacement-BIOS-cultofgba-LICENSE-MIT.txt"
cp "$P/licenses/tinyfiledialogs-zlib.txt" "$P/licenses/stb-MIT-or-public-domain.txt" "$LIC/"
cp "$M/share/licenses/SDL2/LICENSE.txt" "$LIC/SDL2-zlib.txt"
cp "$M/share/licenses/gcc/COPYING3" "$LIC/libgcc_s-libstdc++-GPL-3.0.txt"
cp "$M/share/licenses/gcc/COPYING.RUNTIME" "$LIC/libgcc_s-libstdc++-GCC-Runtime-Library-Exception.txt"
cp "$M/share/licenses/winpthreads/COPYING" "$LIC/libwinpthread-COPYING.txt"
cp "$P/licenses/lato-OFL.txt" "$LIC/font-Lato-OFL-1.1.txt"
cp "$P/licenses/notosymbols2-OFL.txt" "$LIC/font-NotoSansSymbols2-OFL-1.1.txt"
cp "$P/licenses/notoemoji-OFL.txt" "$LIC/flags.png-NotoColorEmoji-OFL-1.1.txt"
cp "$P/licenses/cc-by-sa-4.0.txt" "$LIC/font-OpenMoji-CC-BY-SA-4.0.txt"
cp "$HERE/recomp-ui/assets/common/fonts/NOTICE.md" "$LIC/upstream-fonts-NOTICE.md"
cp "$HERE/recomp-ui/assets/common/img/NOTICE.md" "$LIC/upstream-images-NOTICE.md"
cp "$P/ASSETS-ATTRIBUTION.txt" "$P/THIRD-PARTY.txt" "$LIC/"
# the licences of the MSYS2 packages the tools come from (GCC, binutils, ninja, MinGW-w64, GMP, ...)
# Only the packages that ship (licenses/TOOLS-PACKAGES.txt lists them); never the whole MSYS2 folder.
mkdir -p "$LIC/tools-msys2"
for l in SDL2 binutils crt gcc gettext-runtime headers libgcc libiconv libstdc++ libwinpthread ninja winpthreads zlib zstd; do
    [ -d "$M/share/licenses/$l" ] && cp -r "$M/share/licenses/$l" "$LIC/tools-msys2/$l"
done
cp -r "$P/licenses/tools-extra" "$LIC/tools-extra"
cp "$P/SOURCE-OFFER.txt" "$D/"
bash "$HERE/tools/msys2_inventory.sh" "$D" "$LIC/TOOLS-PACKAGES.txt" "$OUT/sources-list.txt"
for f in README.md README.es.md baserom.md; do cp "$HERE/$f" "$D/docs/"; done
cp "$HERE/docs/PLAYTEST.md" "$HERE/docs/PLAYTEST.es.md" "$D/docs/"
cp "$P/READ-ME-FIRST.txt" "$P/LEEME-PRIMERO.txt" "$D/"

# ---- 6. smoke test: the trimmed compiler, alone, compiles generated code (a few seconds) ----
SMOKE=$OUT/smoke
rm -rf "$SMOKE"; mkdir -p "$SMOKE"
(
    cd "$D"
    PATH="$TOOLS/bin:/c/WINDOWS/system32:/c/WINDOWS" g++ $DEFS \
        -Iprevio/gbarecomp/src/armv4t -Iprevio/gbarecomp/external/arm-recomp-core/profiles/armv4t_gba \
        -O1 -std=gnu++20 -c "$GENERATED/dispatch_table.cpp" -o "$SMOKE/dispatch_table.obj"
) && echo "smoke: the trimmed g++ compiled dispatch_table.cpp" || { echo "SMOKE FAILED: the package's g++ cannot compile generated code"; exit 1; }
rm -rf "$SMOKE"

# ---- 7. the ZIP ----
cd "$OUT"
/c/Windows/System32/tar.exe -a -cf Pedestal-win64.zip Pedestal
echo "package: $D ($(du -sh "$D" | cut -f1))"
sha256sum Pedestal-win64.zip "$D/Pedestal.exe"
