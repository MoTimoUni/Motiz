#!/bin/bash
# Baut Notizblatt. Quellen werden ins Linux-Dateisystem gespiegelt, weil /mnt/c langsam ist.
# Aufruf: tools/build.sh [Ziel ...]
set -eo pipefail
SRC="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${NB_WORK:-$HOME/notizblatt}"
mkdir -p "$WORK/src"
rsync -a --delete --exclude .git "$SRC/" "$WORK/src/"
[ -f "$WORK/build/build.ninja" ] || cmake -G Ninja -S "$WORK/src" -B "$WORK/build" -DCMAKE_BUILD_TYPE=Release >/dev/null
if cmake --build "$WORK/build" -- "${@:-all}" >"$WORK/build.log" 2>&1; then
  grep -A6 'warning:' "$WORK/build.log" | head -60 || true
  echo "BAU OK"
else
  grep -E -A8 'error|FAILED|undefined reference' "$WORK/build.log" | head -"${NB_LINES:-80}"
  echo "BAU FEHLGESCHLAGEN"
  exit 1
fi
