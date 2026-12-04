#!/usr/bin/env bash
# fetch_msys2_sources.sh <sources-list.txt> <out-dir>
#
# Downloads the MSYS2 source packages named in the list written by tools/msys2_inventory.sh (each one holds the
# PKGBUILD, the patches MSYS2 applies and the upstream tarball: the corresponding source of the binaries in the
# download), checks each file's signature with MSYS2's own keyring and writes SHA256SUMS.txt. These files are
# published next to the ZIP, never inside it. Needs curl and MSYS2's gpg; stops on any failed download or signature.
set -euo pipefail

LIST=$(readlink -f "${1:?sources list}")
OUT=${2:?output folder}
MSYS=${MSYS2_ROOT:-/c/msys64}
GPG=$MSYS/usr/bin/gpg.exe
KEYS=$MSYS/etc/pacman.d/gnupg
mkdir -p "$OUT"
cd "$OUT"

while read -r base version url; do
    [ -n "$base" ] || continue
    f=${url##*/}
    for s in "" ".sig"; do
        [ -s "$f$s" ] || curl -sSf -m 1800 -O "$url$s"
    done
    result=$("$GPG" --homedir "$KEYS" --verify "$f.sig" "$f" 2>&1 | grep -o 'Good signature from "[^"]*"' | head -1 || true)
    if [ -z "$result" ]; then echo "fetch_msys2_sources: signature of $f NOT verified" >&2; exit 1; fi
    echo "$f | $result"
done < "$LIST" | tee SIGNATURES.txt

sha256sum ./*.src.tar.zst ./*.sig | sed 's# \./# #' > SHA256SUMS.txt
echo "sources: $(ls ./*.src.tar.zst | wc -l) packages in $OUT"
