#!/bin/bash
# Baut das Installationspaket und legt es in paket/ ab.
set -e
SRC="$(cd "$(dirname "$0")/.." && pwd)"
bash "$SRC/tools/build.sh"
cd "${NB_WORK:-$HOME/notizblatt}/build"; rm -f *.deb; cpack -G DEB >/dev/null
mkdir -p "$SRC/paket"; cp -f *.deb "$SRC/paket/"; ls -la "$SRC/paket"
