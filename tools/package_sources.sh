#!/usr/bin/env bash
# package_sources.sh <sources-folder> <Pedestal-folder> <out-dir>
#
# Builds Pedestal-fuentes-win64.zip: the MSYS2 source packages (fetched and signature-checked by
# tools/fetch_msys2_sources.sh), their SHA256SUMS.txt / SIGNATURES.txt, SOURCES-README.txt and a copy of the package
# inventory (licenses/TOOLS-PACKAGES.txt) of the Pedestal folder they belong to. Published in the same release as
# Pedestal-win64.zip, never inside it. Refuses to run if the source folder does not hold exactly the packages the
# inventory names (a .src.tar.zst per source line, signature included) or if a checksum does not match.
set -euo pipefail
SRC=${1:?sources folder}; PED=${2:?Pedestal folder}; OUT=${3:?output dir}
HERE=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
inv=$PED/licenses/TOOLS-PACKAGES.txt
[ -f "$inv" ] || { echo "package_sources: $inv missing" >&2; exit 1; }
want=$(grep -o 'mingw-w64-[A-Za-z0-9._+-]*\.src\.tar\.zst' "$inv" | sort -u)
[ -n "$want" ] || { echo "package_sources: no source package named in the inventory" >&2; exit 1; }
for f in $want; do
    [ -s "$SRC/$f" ] && [ -s "$SRC/$f.sig" ] || { echo "package_sources: $f or its .sig is missing in $SRC" >&2; exit 1; }
done
have=$(cd "$SRC" && ls ./*.src.tar.zst | sed 's#^\./##' | sort)
[ "$have" = "$want" ] || { echo "package_sources: the folder and the inventory name different packages" >&2; diff <(echo "$want") <(echo "$have") >&2 || true; exit 1; }
(cd "$SRC" && sha256sum -c SHA256SUMS.txt > /dev/null) || { echo "package_sources: SHA256SUMS.txt does not match" >&2; exit 1; }
D=$OUT/Pedestal-fuentes
rm -rf "$D" "$OUT/Pedestal-fuentes-win64.zip"
mkdir -p "$D"
cp "$SRC"/*.src.tar.zst "$SRC"/*.sig "$SRC/SHA256SUMS.txt" "$SRC/SIGNATURES.txt" "$D/"
cp "$HERE/packaging/pedestal/SOURCES-README.txt" "$D/"
cp "$inv" "$D/TOOLS-PACKAGES.txt"
cd "$OUT"
/c/Windows/System32/tar.exe -a -cf Pedestal-fuentes-win64.zip Pedestal-fuentes
echo "package_sources: $(echo "$want" | wc -l) source packages, $(du -sh Pedestal-fuentes-win64.zip | cut -f1)"
sha256sum Pedestal-fuentes-win64.zip
