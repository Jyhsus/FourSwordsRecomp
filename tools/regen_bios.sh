#!/usr/bin/env sh
# Recompiles the freely licensed replacement BIOS (third_party/cultofgba_bios)
# into generated_bios_open/, which the default build links. Needs no file of
# yours. Run after building gba_recompile. GBARECOMP overrides the engine path.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
engine=${GBARECOMP:-"$root/gbarecomp"}
tool=
for candidate in "$engine/build/gba_recompile" "$engine/build/gba_recompile.exe" \
                 "$engine/build/Release/gba_recompile.exe"; do
    [ -x "$candidate" ] && tool=$candidate && break
done
[ -n "$tool" ] || { echo "gba_recompile not found under $engine/build. Build it first." >&2; exit 1; }

bios="$root/third_party/cultofgba_bios"
exec "$tool" --bios "$bios/bios.bin" --config "$bios/recompile.toml" --out "$root/generated_bios_open"
