#!/bin/sh
# Stage and zip the Pandory DX package from a finished build. Usage: sh package.sh <build dir> <out dir>
# Needs: the toolchain checkout (PDX, default /opt/pandorydx), zip.
set -e
B="$1"; OUT="$2"; PDX="${PDX:-/opt/pandorydx}"; HERE=$(cd "$(dirname "$0")" && pwd)
[ -x "$B/mvc2" ] && [ -n "$OUT" ] || { echo "usage: sh package.sh <build dir with mvc2> <out dir>"; exit 2; }
S="$OUT/stage/mvc2"; rm -rf "$OUT/stage"
mkdir -p "$S/pandory/mvc2" "$S/roms_pandory/scripts" "$OUT"
cp "$B/mvc2" "$OUT/mvc2.unstripped"
cp "$B/mvc2" "$S/pandory/mvc2/mvc2"
"$PDX/existing_toolchain_gcc_6.3.1_linaro/bin/arm-linux-gnueabihf-strip" "$S/pandory/mvc2/mvc2"
cp "$HERE/README.txt" "$S/pandory/mvc2/"
cp "$HERE/../../LICENSE" "$S/pandory/mvc2/LICENSE.txt"
cp "$HERE/../../NOTICE.md" "$S/pandory/mvc2/NOTICE.txt"
cp "$HERE/launcher/mvc2.sh" "$S/roms_pandory/scripts/mvc2.sh"
sed -e 's/^MODE=arcade .*/MODE=dc/' -e '2,3c\
# Marvel vs. Capcom 2 (Dreamcast version) launcher for Pandory DX. Lives in <card>/roms_pandory/scripts/;\
# the game is in <card>/pandory/mvc2/, its disc image in <card>/pandory/mvc2/disc/.' "$HERE/launcher/mvc2.sh" > "$S/roms_pandory/scripts/mvc2_dc.sh"
chmod 755 "$S/pandory/mvc2/mvc2" "$S"/roms_pandory/scripts/*.sh
rm -f "$OUT/mvc2.zip"; (cd "$OUT/stage" && zip -q -r -X "$OUT/mvc2.zip" mvc2)
echo "wrote $OUT/mvc2.zip"
